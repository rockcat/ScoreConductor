#pragma once
#include <stdint.h>

struct NoteEvent {
  uint8_t part;       // 1=Soprano, 2=Alto, 3=Tenor, 4=Bass
  uint8_t midiNote;
  uint32_t startMs;   // Notes must be listed in startMs order
  uint16_t durMs;
};

struct Carol {
  const char* title;
  const NoteEvent* notes;
  int count;
};
