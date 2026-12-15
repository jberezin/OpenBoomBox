#include "../src/source_selector.h"
#include <assert.h>
#include <limits.h>

static const int16_t loud[] = {1000, -1000};
static const int16_t quiet[] = {100, -100};

// Calls updateAux every 10 ms from `from` through `to` inclusive.
static void feed(SourceSelector& selector, const int16_t* samples, uint32_t from,
                 uint32_t to) {
  for (uint32_t t = from;; t += 10) {
    selector.updateAux(samples, 2, t);
    if (t == to) break;
    assert(to - t >= 10);
  }
}

// Completes the startup settle period so detection starts at `ready_at`.
static void settle(SourceSelector& selector, uint32_t ready_at) {
  selector.updateAux(loud, 2, ready_at - SourceSelector::aux_startup_settle_ms);
}

int main() {
  // Startup noise is ignored; real audio is confirmed after five loud windows.
  SourceSelector startup;
  feed(startup, loud, 0, 990);
  assert(!startup.useAux());
  feed(startup, loud, 1000, 1490);
  assert(!startup.useAux());
  startup.updateAux(loud, 2, 1500);
  assert(startup.useAux());
  assert(startup.lastLevel() == 1000);

  // Repeated short noise bursts never select AUX.
  SourceSelector bursts;
  settle(bursts, 0);
  for (uint32_t start = 0; start < 10000; start += 1000) {
    feed(bursts, loud, start, start + 390);
    feed(bursts, quiet, start + 400, start + 990);
    assert(!bursts.useAux());
  }

  // Silence timeout and Bluetooth priority.
  SourceSelector selector;
  settle(selector, 0);
  feed(selector, loud, 0, 500);
  assert(selector.useAux());
  feed(selector, quiet, 510, 3490);
  assert(selector.useAux());
  selector.updateAux(quiet, 2, 3500);
  assert(!selector.useAux());
  feed(selector, loud, 3510, 4010);
  assert(selector.useAux());
  selector.setBluetoothPlaying(true, 4020);
  assert(!selector.useAux());
  assert(!selector.shouldMonitorAux());
  selector.setBluetoothPlaying(false, 5000);
  assert(selector.shouldMonitorAux());
  feed(selector, loud, 5000, 5190);
  assert(!selector.useAux());
  feed(selector, loud, 5200, 5700);
  assert(selector.useAux());

  // After an announcement, input is ignored but active AUX stays selected.
  SourceSelector announcement;
  settle(announcement, 0);
  announcement.restartSettle(0);
  feed(announcement, loud, 0, 990);
  assert(!announcement.useAux());
  feed(announcement, loud, 1000, 1500);
  assert(announcement.useAux());
  announcement.restartSettle(3000);
  feed(announcement, quiet, 3000, 4000);
  assert(announcement.useAux());

  // Timers survive millis() wrap-around.
  SourceSelector wrap;
  const int16_t max_negative[] = {INT16_MIN, INT16_MIN};
  settle(wrap, UINT32_MAX - 199);
  feed(wrap, max_negative, UINT32_MAX - 199, 300);
  assert(wrap.useAux());
  feed(wrap, quiet, 310, 3300);
  assert(!wrap.useAux());
}