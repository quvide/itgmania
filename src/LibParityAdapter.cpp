#include "LibParityAdapter.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <exception>
#include <string>
#include <thread>

#include <libparity/libparity.h>

#include "NoteData.h"
#include "RageLog.h"
#include "TimingData.h"
#include "global.h"

// Tech counts and annotations land in the song cache.
static_assert(
    parity::ENGINE_VERSION == 1,
    "libparity output changed: bump FILE_CACHE_VERSION and this check");

namespace LibParityAdapter {

namespace {

const char* LayoutName(int numTracks) {
  switch (numTracks) {
    case 4:
      return "dance-single";
    case 8:
      return "dance-double";
    default:
      return nullptr;
  }
}

bool ToNoteType(const TapNote& tn, parity::NoteType& out) {
  switch (tn.type) {
    case TapNoteType_Tap:
      out = parity::NoteType::Tap;
      return true;
    case TapNoteType_HoldHead:
      out = tn.subType == TapNoteSubType_Roll ? parity::NoteType::Roll
                                              : parity::NoteType::Hold;
      return true;
    case TapNoteType_Mine:
      out = parity::NoteType::Mine;
      return true;
    case TapNoteType_Lift:
      out = parity::NoteType::Lift;
      return true;
    case TapNoteType_Fake:
      out = parity::NoteType::Fake;
      return true;
    default:
      return false;
  }
}

// Beats are row / 48 in double precision; seconds come from TimingData, which
// only computes in float. Seconds leave out the global offset and music rate,
// so cached results don't depend on preferences.
parity::Notedata ToNotedata(const NoteData& in, const TimingData& timing) {
  parity::Notedata notes;
  for (NoteData::all_tracks_const_iterator it =
           in.GetTapNoteRangeAllTracks(0, MAX_NOTE_ROW);
       !it.IsAtEnd(); ++it) {
    parity::NotedataEntry e;
    if (!ToNoteType(*it, e.type)) {
      continue;
    }
    const int row = it.Row();
    e.beat = static_cast<double>(row) / ROWS_PER_BEAT;
    e.col = it.Track();
    e.second = timing.GetElapsedTimeFromBeatNoOffset(NoteRowToBeat(row));
    e.warped = timing.IsWarpAtRow(row);
    e.fake = e.type == parity::NoteType::Fake || timing.IsFakeAtRow(row);
    if (it->type == TapNoteType_HoldHead) {
      e.hold = static_cast<double>(it->iDuration) / ROWS_PER_BEAT;
    }
    notes.push_back(std::move(e));
  }
  std::stable_sort(
      notes.begin(), notes.end(),
      [](const parity::NotedataEntry& a, const parity::NotedataEntry& b) {
        return a.beat < b.beat || (a.beat == b.beat && a.col < b.col);
      });
  return notes;
}

// parity::TechCategory -> TechCountsCategory; Invalid for libparity techs
// ITGmania has no category for (HS, JU, BT, SJ, KS, LX, MD).
TechCountsCategory ToCategory(int tech) {
  switch (tech) {
    case parity::Crossovers:
      return TechCountsCategory_Crossovers;
    case parity::Footswitches:
      return TechCountsCategory_Footswitches;
    case parity::Sideswitches:
      return TechCountsCategory_Sideswitches;
    case parity::Jacks:
      return TechCountsCategory_Jacks;
    case parity::Brackets:
      return TechCountsCategory_Brackets;
    case parity::Doublesteps:
      return TechCountsCategory_Doublesteps;
    default:
      return TechCountsCategory_Invalid;
  }
}

struct TechProfileJob {
  std::weak_ptr<TechProfile> profile;
  const char* layoutName;
  parity::Notedata notes;
};

void FillTechProfile(TechProfileJob& job) {
  std::optional<parity::ParityAnalysis> result;
  try {
    result = parity::analyze(job.layoutName, job.notes);
  } catch (const std::exception& e) {
    LOG->Warn("libparity failed: %s", e.what());
  }
  std::vector<std::vector<std::pair<int, int>>> bins(parity::TechCategoryCount);
  auto add = [&](double beat, uint32_t techs) {
    const int measure = static_cast<int>(std::floor(beat / 4));
    for (int t = 0; t < parity::TechCategoryCount; t++) {
      if (!(techs >> t & 1)) {
        continue;
      }
      if (bins[t].empty() || bins[t].back().first != measure) {
        bins[t].emplace_back(measure, 0);
      }
      bins[t].back().second++;
    }
  };
  if (result) {
    // rows and mine rows are each in beat order; merge them so bins stay sorted
    size_t mine = 0;
    for (const parity::AnalysisRow& row : result->rows) {
      for (; mine < result->mineRows.size() &&
             result->mineRows[mine].beat < row.beat;
           mine++) {
        add(result->mineRows[mine].beat, result->mineRows[mine].techs);
      }
      add(row.beat, row.techs);
    }
    for (; mine < result->mineRows.size(); mine++) {
      add(result->mineRows[mine].beat, result->mineRows[mine].techs);
    }
  }
  if (std::shared_ptr<TechProfile> profile = job.profile.lock()) {
    std::lock_guard<std::mutex> lock(profile->mutex);
    profile->bins = std::move(bins);
    profile->state = result ? TechProfile::Ready : TechProfile::Failed;
  }
}

// One thread, started on first use; at exit it finishes the chart it is on.
class TechProfileWorker {
 public:
  ~TechProfileWorker() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stop_ = true;
      jobs_.clear();
    }
    wake_.notify_all();
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  void Push(TechProfileJob job) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!thread_.joinable()) {
      thread_ = std::thread([this] { Run(); });
    }
    jobs_.push_back(std::move(job));
    wake_.notify_one();
  }

 private:
  void Run() {
    for (;;) {
      TechProfileJob job;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        wake_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
        if (stop_) {
          return;
        }
        job = std::move(jobs_.back());
        jobs_.pop_back();
      }
      if (!job.profile.expired()) {
        FillTechProfile(job);
      }
    }
  }

  std::mutex mutex_;
  std::condition_variable wake_;
  std::deque<TechProfileJob> jobs_;
  bool stop_ = false;
  std::thread thread_;
};

}  // namespace

const char* TechCode(int tech) {
  return tech >= 0 && tech < parity::TechCategoryCount
             ? parity::TECH_INFO[tech].code
             : nullptr;
}

std::shared_ptr<TechProfile> QueueTechProfile(
    const NoteData& noteData, const TimingData& timing) {
  auto profile = std::make_shared<TechProfile>();
  const char* layoutName = LayoutName(noteData.GetNumTracks());
  if (layoutName == nullptr || parity::stageLayout(layoutName) == nullptr) {
    profile->state = TechProfile::Failed;
    return profile;
  }
  static TechProfileWorker worker;
  worker.Push({profile, layoutName, ToNotedata(noteData, timing)});
  return profile;
}

bool SupportsStepsType(StepsType st) {
  switch (st) {
    case StepsType_dance_single:
    case StepsType_dance_couple:
    case StepsType_dance_double:
    case StepsType_dance_routine:
      return true;
    default:
      return false;
  }
}

bool Analyze(
    const NoteData& noteData, const TimingData& timing, TechCounts& out,
    std::vector<NoteAnnotation>& annotations) {
  const char* layoutName = LayoutName(noteData.GetNumTracks());
  if (layoutName == nullptr) {
    return false;
  }
  // nullptr for steps types libparity does not support (dance-double)
  const parity::StageLayout* layout = parity::stageLayout(layoutName);
  if (layout == nullptr) {
    return false;
  }

  const parity::Notedata notes = ToNotedata(noteData, timing);
  std::optional<parity::ParityAnalysis> result;
  try {
    result = parity::analyze(layoutName, notes);
  } catch (const std::exception& e) {
    LOG->Warn("libparity failed: %s", e.what());
    return false;
  }
  if (!result) {
    return false;
  }

  std::vector<NoteAnnotation> rowAnnotations(result->rows.size());
  std::vector<bool> upNote(result->rows.size()), downNote(result->rows.size());
  for (size_t i = 0; i < rowAnnotations.size(); i++) {
    rowAnnotations[i].beat = static_cast<float>(result->rows[i].beat);
    rowAnnotations[i].whereTheFeetAre.assign(
        NUM_Foot, NOTE_ANNOTATION_NO_COLUMN);
  }
  for (size_t n = 0; n < notes.size(); n++) {
    const int row = result->noteRows[n];
    if (row < 0 || result->feet[n] == parity::Foot::NONE) {
      continue;
    }
    const int col = notes[n].col;
    rowAnnotations[row].whereTheFeetAre[result->feet[n]] =
        static_cast<int8_t>(col);
    upNote[row] = upNote[row] || std::find(layout->upArrows.begin(),
                                           layout->upArrows.end(),
                                           col) != layout->upArrows.end();
    downNote[row] = downNote[row] || std::find(layout->downArrows.begin(),
                                               layout->downArrows.end(),
                                               col) != layout->downArrows.end();
  }

  for (size_t i = 0; i < rowAnnotations.size(); i++) {
    NoteAnnotation& ann = rowAnnotations[i];
    for (int t = 0; t < parity::TechCategoryCount; t++) {
      if (!(result->rows[i].techs >> t & 1)) {
        continue;
      }
      const TechCountsCategory cat = ToCategory(t);
      if (cat == TechCountsCategory_Invalid) {
        continue;
      }
      ann.tech.push_back(cat);
      if (cat == TechCountsCategory_Footswitches) {
        if (upNote[i]) {
          ann.tech.push_back(TechCountsCategory_UpFootswitches);
        }
        if (downNote[i]) {
          ann.tech.push_back(TechCountsCategory_DownFootswitches);
        }
      }
    }
    for (TechCountsCategory cat : ann.tech) {
      out[cat] += 1;
    }
  }
  annotations = std::move(rowAnnotations);
  return true;
}

}  // namespace LibParityAdapter
