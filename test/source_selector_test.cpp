#include "../src/source_selector.h"
#include <assert.h>
#include <limits.h>

int main() {
  const int16_t loud[] = {1000, -1000};
  const int16_t quiet[] = {100, -100};
  SourceSelector selector;

  selector.updateAux(quiet, 2, 0);
  selector.updateAux(quiet, 2, 500);
  assert(!selector.useAux());
  selector.updateAux(loud, 2, 501);
  selector.updateAux(loud, 2, 599);
  assert(!selector.useAux());
  selector.updateAux(loud, 2, 600);
  assert(selector.useAux());
  selector.setBluetoothPlaying(true, 601);
  assert(!selector.useAux());
  assert(!selector.shouldMonitorAux());
  selector.updateAux(loud, 2, 2000);
  selector.setBluetoothPlaying(true, 2000);
  assert(!selector.shouldMonitorAux());
  selector.setBluetoothPlaying(false, 2000);
  assert(selector.shouldMonitorAux());
  assert(!selector.useAux());
  selector.updateAux(loud, 2, 2199);
  assert(!selector.useAux());
  selector.updateAux(loud, 2, 2200);
  selector.setBluetoothPlaying(false, 2250);
  selector.updateAux(loud, 2, 2300);
  assert(selector.useAux());
  selector.updateAux(quiet, 2, 5299);
  assert(selector.useAux());
  selector.updateAux(quiet, 2, 5300);
  assert(!selector.useAux());

  SourceSelector resume_wrap;
  resume_wrap.setBluetoothPlaying(true, UINT32_MAX - 100);
  resume_wrap.setBluetoothPlaying(false, UINT32_MAX - 50);
  resume_wrap.updateAux(loud, 2, 148);
  resume_wrap.updateAux(loud, 2, 149);
  assert(!resume_wrap.useAux());
  resume_wrap.updateAux(loud, 2, 249);
  assert(resume_wrap.useAux());

  SourceSelector transient;
  transient.updateAux(loud, 2, 0);
  for (int i = 1; i <= 10; ++i) transient.updateAux(quiet, 2, i * 10);
  assert(!transient.useAux());

  SourceSelector intermittent;
  intermittent.updateAux(loud, 2, 0);
  intermittent.updateAux(quiet, 2, 50);
  intermittent.updateAux(loud, 2, 100);
  assert(intermittent.useAux());

  SourceSelector wrap;
  const int16_t max_negative[] = {INT16_MIN, INT16_MIN};
  wrap.updateAux(max_negative, 2, UINT32_MAX - 50);
  wrap.updateAux(max_negative, 2, 49);
  assert(wrap.useAux());
  wrap.updateAux(quiet, 2, 3049);
  assert(!wrap.useAux());
}
