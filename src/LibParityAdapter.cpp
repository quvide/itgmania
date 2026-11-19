#include "LibParityAdapter.h"

#include <algorithm>
#include <exception>
#include <string>

#include "NoteData.h"
#include "RageLog.h"
#include "TimingData.h"
#include "global.h"
#include "libparity.h"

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
    if (parity::isHoldNote(e)) {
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
// ITGmania has no category for (HS, JU, BT, SJ, KS).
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

std::string LabelKey(double beat, int col) {
  return parity::toFixed3(beat) + "-" + std::to_string(col);
}

}  // namespace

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
  const parity::StageLayout* layout = parity::getStageLayout(layoutName);

  const parity::Notedata notes = ToNotedata(noteData, timing);
  if (notes.empty()) {
    return false;
  }
  double lastBeat = 0;
  for (const parity::NotedataEntry& n : notes) {
    lastBeat = std::max(lastBeat, n.beat + n.hold);
  }

  parity::ParityInternals engine(layoutName);
  std::optional<parity::ParityComputeData> result;
  try {
    result = engine.computeBatch(-1, lastBeat + 4, notes);
  } catch (const std::exception& e) {
    LOG->Warn("libparity failed: %s", e.what());
    return false;
  }
  if (!result) {
    return false;
  }

  const std::vector<parity::Row>& rows = engine.notedataRows;
  std::vector<NoteAnnotation> rowAnnotations;
  rowAnnotations.reserve(rows.size());
  for (size_t i = 0; i < rows.size(); i++) {
    const parity::Row& row = rows[i];
    NoteAnnotation ann;
    ann.beat = static_cast<float>(row.beat);
    ann.whereTheFeetAre.assign(NUM_Foot, NOTE_ANNOTATION_NO_COLUMN);

    bool upNote = false;
    bool downNote = false;
    for (int col = 0; col < layout->columnCount; col++) {
      const parity::NotedataEntry* note = row.notes[col];
      if (note == nullptr) {
        continue;
      }
      auto label = result->parityLabels.find(LabelKey(note->beat, col));
      if (label == result->parityLabels.end() ||
          label->second == parity::Foot::NONE) {
        continue;
      }
      ann.whereTheFeetAre[label->second] = static_cast<int8_t>(col);
      upNote |= parity::includes(layout->upArrows, col);
      downNote |= parity::includes(layout->downArrows, col);
    }

    const uint32_t techs =
        i < result->techRows.size() ? result->techRows[i] : 0;
    for (int t = 0; t < parity::TechCategoryCount; t++) {
      if (!(techs >> t & 1)) {
        continue;
      }
      const TechCountsCategory cat = ToCategory(t);
      if (cat == TechCountsCategory_Invalid) {
        continue;
      }
      ann.tech.push_back(cat);
      if (cat == TechCountsCategory_Footswitches) {
        if (upNote) {
          ann.tech.push_back(TechCountsCategory_UpFootswitches);
        }
        if (downNote) {
          ann.tech.push_back(TechCountsCategory_DownFootswitches);
        }
      }
    }
    for (TechCountsCategory cat : ann.tech) {
      out[cat] += 1;
    }
    rowAnnotations.push_back(std::move(ann));
  }
  annotations = std::move(rowAnnotations);
  return true;
}

}  // namespace LibParityAdapter
