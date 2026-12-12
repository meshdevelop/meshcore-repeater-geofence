// meshdevelop fork: after `set radio.fem.rxgain on|off` the repeater resets its
// noise floor estimate, which otherwise cannot follow a jump up of ~20 dB when
// the LNA is switched on. The command check and the pending-reset logic.
#include <gtest/gtest.h>

#include "../../examples/simple_repeater/FemRxGainChange.h"

TEST(FemRxGainChange, RecognisesASuccessfulChange) {
  EXPECT_TRUE(FemRxGainChange::isChange("set radio.fem.rxgain on", "OK - LoRa FEM RX gain on"));
  EXPECT_TRUE(FemRxGainChange::isChange("set radio.fem.rxgain off", "OK - LoRa FEM RX gain off"));
}

TEST(FemRxGainChange, IgnoresFailures) {
  EXPECT_FALSE(FemRxGainChange::isChange("set radio.fem.rxgain on", "Error: unsupported"));
  EXPECT_FALSE(FemRxGainChange::isChange("set radio.fem.rxgain on", "Error: failed to apply LoRa FEM RX gain"));
  EXPECT_FALSE(FemRxGainChange::isChange("set radio.fem.rxgain maybe", "Error: state must be on or off"));
  EXPECT_FALSE(FemRxGainChange::isChange("set radio.fem.rxgain on", ""));
}

TEST(FemRxGainChange, IgnoresOtherCommands) {
  EXPECT_FALSE(FemRxGainChange::isChange("get radio.fem.rxgain", "> on"));
  EXPECT_FALSE(FemRxGainChange::isChange("set radio.fem.txgain on", "OK"));
  EXPECT_FALSE(FemRxGainChange::isChange("set radio.rxgain on", "OK"));
  EXPECT_FALSE(FemRxGainChange::isChange("set radio.fem.rxgainx on", "OK"));
  EXPECT_FALSE(FemRxGainChange::isChange("set radio.fem.rxgain", "OK"));
  EXPECT_FALSE(FemRxGainChange::isChange(nullptr, "OK"));
  EXPECT_FALSE(FemRxGainChange::isChange("set radio.fem.rxgain on", nullptr));
}

// Stands in for the radio: resetAGC() only takes effect when the radio is idle,
// and a successful reset leaves the noise floor at 0.
struct FakeRadio {
  bool busy = false;
  int noise_floor = -112;
  int resets = 0;
  void resetAGC() {
    if (busy) return;
    noise_floor = 0;
    resets++;
  }
};

static void step(FemRxGainChange::PendingReset& p, FakeRadio& r) {
  p.poll(r.busy, [&] { r.resetAGC(); return r.noise_floor; });
}

TEST(FemRxGainChangePending, NothingWithoutAChange) {
  FemRxGainChange::PendingReset p;
  FakeRadio r;
  step(p, r);
  EXPECT_EQ(r.resets, 0);
  EXPECT_FALSE(p.pending());
}

TEST(FemRxGainChangePending, ResetsOnceWhenIdle) {
  FemRxGainChange::PendingReset p;
  FakeRadio r;
  p.mark();
  EXPECT_TRUE(p.pending());
  step(p, r);
  EXPECT_EQ(r.resets, 1);
  EXPECT_EQ(r.noise_floor, 0);
  EXPECT_FALSE(p.pending());
  step(p, r);
  EXPECT_EQ(r.resets, 1);
}

TEST(FemRxGainChangePending, WaitsWhileReceiving) {
  FemRxGainChange::PendingReset p;
  FakeRadio r;
  p.mark();
  r.busy = true;
  step(p, r);
  step(p, r);
  EXPECT_EQ(r.resets, 0);
  EXPECT_TRUE(p.pending());
  r.busy = false;
  step(p, r);
  EXPECT_EQ(r.resets, 1);
  EXPECT_FALSE(p.pending());
}

TEST(FemRxGainChangePending, RetriesWhenTheResetWasSkipped) {
  // resetAGC() also skips when a received packet is waiting to be read; the
  // noise floor is then still set, so the reset stays pending.
  FemRxGainChange::PendingReset p;
  int calls = 0;
  p.mark();
  p.poll(false, [&] { calls++; return -112; });
  EXPECT_TRUE(p.pending());
  p.poll(false, [&] { calls++; return 0; });
  EXPECT_FALSE(p.pending());
  EXPECT_EQ(calls, 2);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
