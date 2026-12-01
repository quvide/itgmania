#ifndef LIB_PARITY_ADAPTER_H
#define LIB_PARITY_ADAPTER_H

#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "GameConstantsAndTypes.h"
#include "NoteAnnotation.h"
#include "TechCounts.h"

class NoteData;
class TimingData;

// The only translation unit that sees libparity (extern/libparity): turns
// NoteData + TimingData into libparity notes and maps its result back to
// TechCounts and NoteAnnotations.
namespace LibParityAdapter {

bool SupportsStepsType(StepsType st);

// libparity's two-letter code of a tech ("XO"), nullptr past the last one.
const char* TechCode(int tech);

// Where each tech is in one chart, filled in by the background thread.
struct TechProfile {
  enum State { Queued, Ready, Failed };
  std::mutex mutex;
  State state = Queued;
  // indexed by tech: (measure from 0, occurrences), ascending
  std::vector<std::vector<std::pair<int, int>>> bins;
};

// Hands the chart to the background thread and returns the profile it will
// fill in; the latest chart queued is analyzed first. A profile nobody holds
// any more by the time its turn comes is skipped.
std::shared_ptr<TechProfile> QueueTechProfile(
    const NoteData& noteData, const TimingData& timing);

// `out` must be zeroed by the caller. Returns false (and leaves `out` and
// `annotations` untouched) when the chart can't be analyzed.
bool Analyze(
    const NoteData& noteData, const TimingData& timing, TechCounts& out,
    std::vector<NoteAnnotation>& annotations);

}  // namespace LibParityAdapter

#endif
