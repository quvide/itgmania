#ifndef NOTE_ANNOTATION_H
#define NOTE_ANNOTATION_H

#include <cstdint>
#include <string>
#include <vector>

#include "TechCountsCategory.h"

// Values match libparity's parity::Foot.
enum Foot {
  Foot_None = 0,
  Foot_LeftHeel,
  Foot_LeftToe,
  Foot_RightHeel,
  Foot_RightToe,
  NUM_Foot,
  Foot_Invalid
};
const std::string& FootToString(Foot f);
const std::string& FootToLocalizedString(Foot f);

const int8_t NOTE_ANNOTATION_NO_COLUMN = -1;

struct NoteAnnotation {
  float beat;
  // indexed by Foot, NUM_Foot entries
  std::vector<int8_t> whereTheFeetAre;
  std::vector<TechCountsCategory> tech;
  // a bit per libparity TechCategory; mine-only rows (MD) carry only these
  uint16_t parityTechs = 0;

  static void FromString(
      const std::string& input, std::vector<NoteAnnotation>& out);
  static std::string ToString(std::vector<NoteAnnotation>& annotations);
};

struct NoteAnnotationCache {
  std::string compressed;
  mutable std::vector<NoteAnnotation> decompressed;
  const std::string& GetCompressed() const;
  const std::vector<NoteAnnotation>& GetNoteAnnotations() const;
  void Compress();
};

#endif
