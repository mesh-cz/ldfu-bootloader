// LDFU updater: one update session with a repeater (sections 3, 4 and 6.2).
// Blocking; reports progress as JSON events and polls `cancelled` often.
#pragma once
#include <stdint.h>

namespace session
{
  struct Params
  {
    uint32_t id;                 // repeater id from its beacon
    uint32_t freq;               // frequency its beacon was heard on
    uint8_t  token[8];           // zeros when the repeater asks for none
    uint8_t  slot;               // stored firmware to send (store.h)
    bool     resume;             // the beacon offers a suspended session of this image
  };

  typedef bool (*CancelFn)();

  // Returns true when the repeater accepted the image (or, if the last
  // acknowledgement was lost, stopped beaconing after FINISH).
  bool run(const Params &p, CancelFn cancelled);
}
