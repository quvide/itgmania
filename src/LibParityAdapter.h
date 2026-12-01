#ifndef LIB_PARITY_ADAPTER_H
#define LIB_PARITY_ADAPTER_H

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

// libparity's two-letter code of a NoteAnnotation::parityTechs bit ("XO"),
// nullptr past the last one.
const char* TechCode(int tech);

// `out` must be zeroed by the caller. Returns false (and leaves `out` and
// `annotations` untouched) when the chart can't be analyzed.
bool Analyze(
    const NoteData& noteData, const TimingData& timing, TechCounts& out,
    std::vector<NoteAnnotation>& annotations);

}  // namespace LibParityAdapter

#endif
