#include "z906_core.h"

#include <string.h>

namespace z906 {

// ---------------------------------------------------------------- helpers

uint8_t inputToCommand(uint8_t input) {
  static const uint8_t cmd[7] = {0, CMD_INPUT_1, CMD_INPUT_2, CMD_INPUT_3, CMD_INPUT_4, CMD_INPUT_5, CMD_INPUT_6};
  return input <= 6 ? cmd[input] : 0;
}

uint8_t commandToInput(uint8_t cmd) {
  for (uint8_t n = 1; n <= 6; n++) {
    if (inputToCommand(n) == cmd) return n;
  }
  return 0;
}

uint8_t effectToCommand(Effect fx) {
  switch (fx) {
    case FX_3D: return CMD_FX_3D;
    case FX_2_1: return CMD_FX_2_1;
    case FX_4_1: return CMD_FX_4_1;
    case FX_NONE: return CMD_FX_NONE;
    default: return 0;
  }
}

static bool commandToEffect(uint8_t cmd, Effect& fx) {
  switch (cmd) {
    case CMD_FX_3D: fx = FX_3D; return true;
    case CMD_FX_2_1: fx = FX_2_1; return true;
    case CMD_FX_4_1: fx = FX_4_1; return true;
    case CMD_FX_NONE: fx = FX_NONE; return true;
    default: return false;
  }
}

uint8_t frameChecksum(const uint8_t* fromType, size_t n) {
  uint8_t sum = 0;
  for (size_t i = 0; i < n; i++) sum = (uint8_t)(sum + fromType[i]);
  return (uint8_t)(0x100 - sum);
}

uint8_t percentToLevel(int percent) {
  if (percent < 0) percent = 0;
  if (percent > 100) percent = 100;
  return (uint8_t)((percent * MAX_LEVEL * 2 + 100) / 200);
}

uint8_t levelToPercent(uint8_t level) {
  if (level > MAX_LEVEL) level = MAX_LEVEL;
  return (uint8_t)((level * 200 + MAX_LEVEL) / (2 * MAX_LEVEL));
}

bool Core::stepInfo(uint8_t cmd, Channel& ch, int& dir) {
  switch (cmd) {
    case CMD_MAIN_UP: ch = CH_MAIN; dir = +1; return true;
    case CMD_MAIN_DOWN: ch = CH_MAIN; dir = -1; return true;
    case CMD_SUB_UP: ch = CH_SUB; dir = +1; return true;
    case CMD_SUB_DOWN: ch = CH_SUB; dir = -1; return true;
    case CMD_CENTER_UP: ch = CH_CENTER; dir = +1; return true;
    case CMD_CENTER_DOWN: ch = CH_CENTER; dir = -1; return true;
    case CMD_REAR_UP: ch = CH_REAR; dir = +1; return true;
    case CMD_REAR_DOWN: ch = CH_REAR; dir = -1; return true;
    default: return false;
  }
}

uint8_t Core::stepCommand(Channel ch, int dir) {
  switch (ch) {
    case CH_MAIN: return dir > 0 ? CMD_MAIN_UP : CMD_MAIN_DOWN;
    case CH_SUB: return dir > 0 ? CMD_SUB_UP : CMD_SUB_DOWN;
    case CH_CENTER: return dir > 0 ? CMD_CENTER_UP : CMD_CENTER_DOWN;
    default: return dir > 0 ? CMD_REAR_UP : CMD_REAR_DOWN;
  }
}

static bool isMultiByteRequest(uint8_t b) {
  // requests the amp answers with an 0xAA frame; nothing else may be sent
  // to the amp until that frame is complete
  return b == CMD_READ_STATUS || b == CMD_READ_IDLE || b == CMD_READ_INPUT_VOLUME || b == CMD_READ_TEMPERATURE;
}

// ---------------------------------------------------------------- lifecycle

Core::Core(Io& io, const Config& cfg) : io_(io), cfg_(cfg) {
  for (int i = 0; i < CH_COUNT; i++) {
    target_[i] = NO_LEVEL;
    strikes_[i] = 0;
    target_since_[i] = 0;
  }
}

void Core::poll(bool link_signal_ok) {
  now_ = io_.millis();

  if (!link_signal_ok) {
    if (bad_samples_ < 255) bad_samples_++;
    if (link_ == LINK_SETTLING) {
      link_ = LINK_DOWN;
    } else if (link_ == LINK_UP && bad_samples_ >= cfg_.link_down_samples) {
      linkDown();
    }
  } else {
    bad_samples_ = 0;
    if (link_ == LINK_DOWN) {
      link_ = LINK_SETTLING;
      link_since_ = now_;
    }
    if (link_ == LINK_SETTLING && since(link_since_) >= cfg_.link_up_ms) linkUp();
  }

  if (link_ == LINK_DOWN) {
    drainDiscard();   // console off / booting / unplugged: whatever is on the wires is noise
    if (down_power_pending_ && since(link_since_) >= cfg_.power_off_after_down_ms) {
      // Console really is off (not a glitch on the sense pins): the amp cuts
      // speaker power as soon as the console is gone.
      down_power_pending_ = false;
      if (st_.power != 0) {
        st_.power = 0;
        changed();
      }
    }
    return;
  }
  if (link_ == LINK_SETTLING) return;   // leave bytes in the UART buffers until we know

  readConsole();
  readAmp();
  timeouts();
  pumpConsole();
  controller();
  updateBusy();
}

void Core::linkUp() {
  link_ = LINK_UP;
  link_since_ = now_;
  last_con_rx_ = now_;
  last_amp_rx_ = now_;
  arx_ = ARX_IDLE;
  fpos_ = 0;
  pending_ = OWNER_NONE;
  guard_ = false;
  hold_head_ = hold_count_ = 0;
  ctrack_ = 0;
  need_status_ = true;          // learn the real state (reply stays between us and the amp)
  down_power_pending_ = false;
  st_.link_up = true;
  stats_.link_ups++;
  io_.trace(TR_EVENT, EV_LINK_UP);
  changed();
}

void Core::linkDown() {
  link_ = LINK_DOWN;
  link_since_ = now_;
  down_power_pending_ = true;
  stats_.dropped_console += hold_count_;
  hold_head_ = hold_count_ = 0;
  arx_ = ARX_IDLE;
  fpos_ = 0;
  pending_ = OWNER_NONE;
  guard_ = false;
  ctrack_ = 0;
  cancelCommands();
  st_.link_up = false;
  st_.muted = false;
  mute_restore_ = NO_LEVEL;
  stats_.link_downs++;
  io_.trace(TR_EVENT, EV_LINK_DOWN);
  changed();
}

void Core::drainDiscard() {
  for (int n = 0; n < 256 && io_.ampAvailable() > 0; n++) {
    int v = io_.ampRead();
    if (v < 0) break;
    stats_.dropped_amp++;
    io_.trace(TR_AMP_DROPPED, (uint8_t)v);
  }
  for (int n = 0; n < 256 && io_.consoleAvailable() > 0; n++) {
    int v = io_.consoleRead();
    if (v < 0) break;
    stats_.dropped_console++;
    io_.trace(TR_CON_DROPPED, (uint8_t)v);
  }
}

void Core::cancelCommands() {
  for (int i = 0; i < CH_COUNT; i++) {
    target_[i] = NO_LEVEL;
    strikes_[i] = 0;
  }
  inflight_ = 0;
  await_ = AW_NONE;
  await_tries_ = 0;
  await_resend_ = false;
  want_power_ = -1;
  want_effect_ = FX_UNKNOWN;
  seq_ = SEQ_NONE;
  wait_status_ = false;
  idle_reset_due_ = false;
}

// ---------------------------------------------------------------- console -> amp

void Core::readConsole() {
  for (int n = 0; n < 64 && io_.consoleAvailable() > 0; n++) {
    int v = io_.consoleRead();
    if (v < 0) break;
    last_con_rx_ = now_;
    if (hold_count_ >= sizeof(hold_)) {
      // Should never happen (the console sends a handful of bytes at a time).
      // Stop holding back rather than lose console input.
      stats_.hold_overflows++;
      pending_ = OWNER_NONE;
      guard_ = false;
      pumpConsole();
    }
    hold_[(hold_head_ + hold_count_) % sizeof(hold_)] = (uint8_t)v;
    hold_count_++;
    if (hold_count_ > stats_.hold_max) stats_.hold_max = hold_count_;
  }
}

void Core::pumpConsole() {
  while (hold_count_ > 0) {
    // While the amp owes someone a multi-byte reply nothing more may be sent
    // to it (it corrupts the reply). A console frame already under way is
    // always finished.
    if (blocked() && ctrack_ == 0) break;
    uint8_t b = hold_[hold_head_];
    hold_head_ = (uint16_t)((hold_head_ + 1) % sizeof(hold_));
    hold_count_--;
    io_.ampWrite(&b, 1);
    stats_.bytes_con_to_amp++;
    io_.trace(TR_CON_TO_AMP, b);
    trackConsoleByte(b);
  }
}

void Core::trackConsoleByte(uint8_t b) {
  // Follow console -> amp multi-byte messages (config write, speaker test,
  // idle time) so their payload is never mistaken for commands and we never
  // inject our own bytes into the middle of one.
  switch (ctrack_) {
    case 1: ctrack_ = 2; return;
    case 2: ctrack_left_ = (uint16_t)(b + 1); ctrack_ = 3; return;
    case 3:
      if (--ctrack_left_ == 0) {
        ctrack_ = 0;
        stats_.console_frames++;
        need_status_ = true;    // a config write changes amp state without any echo
      }
      return;
    default: break;
  }
  if (b == CMD_FRAME) {
    ctrack_ = 1;
    return;
  }

  Channel ch;
  int dir;
  if (stepInfo(b, ch, dir)) {
    // Someone is turning the knob: the console wins over a remote volume
    // change that is still in progress (except the mute/restore around an
    // input change, which has to finish).
    bool in_sequence = (ch == CH_MAIN && seq_ != SEQ_NONE && seq_ != SEQ_WAIT_STATUS);
    if (!in_sequence) {
      target_[ch] = NO_LEVEL;
      if (ch == CH_MAIN && mute_restore_ != NO_LEVEL) {
        mute_restore_ = NO_LEVEL;
        st_.muted = false;
        changed();
      }
    }
  }
  if (isMultiByteRequest(b)) {
    pending_ = OWNER_CONSOLE;
    pending_since_ = now_;
    pending_echo_ = 0;
  }
}

// ---------------------------------------------------------------- amp -> console

void Core::readAmp() {
  for (int n = 0; n < 96 && io_.ampAvailable() > 0; n++) {
    int v = io_.ampRead();
    if (v < 0) break;
    onAmpByte((uint8_t)v);
  }
}

void Core::onAmpByte(uint8_t b) {
  last_amp_rx_ = now_;
  switch (arx_) {
    case ARX_QUARANTINE:
      stats_.dropped_amp++;
      io_.trace(TR_AMP_DROPPED, b);
      return;
    case ARX_FRAME:
      fbuf_[fpos_++] = b;
      if (fpos_ == 3) {
        if (b > cfg_.max_frame_data || (size_t)b + 4 > sizeof(fbuf_)) badFrame(EV_FRAME_BAD_LENGTH, true);
        return;
      }
      if (fpos_ > 3 && fpos_ == (uint8_t)(fbuf_[2] + 4)) finishFrame();
      return;
    case ARX_IDLE:
    default:
      if (b == CMD_FRAME) {
        arx_ = ARX_FRAME;
        fbuf_[0] = b;
        fpos_ = 1;
        return;
      }
      onAmpSingle(b);
      return;
  }
}

void Core::onAmpSingle(uint8_t b) {
  if (pending_ == OWNER_ESP && pending_echo_ != 0 && b == pending_echo_) {
    pending_echo_ = 0;            // echo that precedes the reply to our own request
    io_.trace(TR_AMP_SWALLOWED, b);
    return;
  }

  Channel ch;
  int dir;
  Effect fx;
  uint8_t in;
  if (stepInfo(b, ch, dir)) {
    if (st_.known) {
      int n = (int)st_.level[ch] + dir;
      if (n >= 0 && n <= MAX_LEVEL) {
        st_.level[ch] = (uint8_t)n;
        changed();
      }
    }
    if (inflight_ > 0 && b == inflight_cmd_) {
      inflight_--;
      inflight_since_ = now_;
    }
  } else if ((in = commandToInput(b)) != 0) {
    if (st_.input != in) {
      st_.input = in;
      changed();
    }
  } else if (commandToEffect(b, fx)) {
    if (st_.input >= 1 && st_.input <= 6 && st_.effect[st_.input - 1] != fx) {
      st_.effect[st_.input - 1] = fx;
      changed();
    }
  } else if (b == CMD_SPEAKERS_ON || b == CMD_SPEAKERS_OFF) {
    int8_t p = (b == CMD_SPEAKERS_ON) ? 1 : 0;
    if (st_.power != p) {
      st_.power = p;
      changed();
    }
  } else if (b >= CMD_DECODE_FIRST && b <= CMD_DECODE_LAST) {
    if (st_.decode != b) {
      st_.decode = b;
      changed();
    }
  }

  if (await_ != AW_NONE && !await_resend_ && b == await_byte_) awaitDone(true);

  // The console needs every echo to keep its own display in step.
  io_.consoleWrite(&b, 1);
  stats_.bytes_amp_to_con++;
  io_.trace(TR_AMP_TO_CON, b);
}

void Core::finishFrame() {
  uint8_t len = fbuf_[2];
  uint8_t total = (uint8_t)(len + 4);
  uint8_t sum = 0;
  for (uint8_t i = 1; i < total; i++) sum = (uint8_t)(sum + fbuf_[i]);
  if (sum != 0) {
    badFrame(EV_FRAME_BAD_CHECKSUM, true);
    return;
  }

  stats_.frames_ok++;
  if (pending_ == OWNER_ESP && cfg_.swallow_own_replies) {
    // Reply to a request the console never made. A running console is thrown
    // off by an amp-format status frame (protocol.rst, "Digital signal
    // status"), so it stays between us and the amp.
    stats_.frames_swallowed++;
    for (uint8_t i = 0; i < total; i++) io_.trace(TR_AMP_SWALLOWED, fbuf_[i]);
  } else {
    io_.consoleWrite(fbuf_, total);
    stats_.bytes_amp_to_con += total;
    for (uint8_t i = 0; i < total; i++) io_.trace(TR_AMP_TO_CON, fbuf_[i]);
  }
  io_.trace(TR_EVENT, EV_FRAME_OK);

  if (fbuf_[1] == FRAME_STATUS) parseStatus(fbuf_ + 3, len);

  arx_ = ARX_IDLE;
  fpos_ = 0;
  clearPending();
}

void Core::badFrame(uint8_t event, bool quarantine) {
  if (event == EV_FRAME_BAD_CHECKSUM) stats_.checksum_errors++;
  else if (event == EV_FRAME_BAD_LENGTH) stats_.frame_length_errors++;
  else stats_.frame_timeouts++;

  if (cfg_.forward_bad_frames && event == EV_FRAME_BAD_CHECKSUM && pending_ != OWNER_ESP) {
    io_.consoleWrite(fbuf_, fpos_);
    stats_.bytes_amp_to_con += fpos_;
    for (uint8_t i = 0; i < fpos_; i++) io_.trace(TR_AMP_TO_CON, fbuf_[i]);
  } else {
    stats_.dropped_amp += fpos_;
    for (uint8_t i = 0; i < fpos_; i++) io_.trace(TR_AMP_DROPPED, fbuf_[i]);
  }
  io_.trace(TR_EVENT, event);

  // After a corrupt frame we no longer know where messages start. Bytes that
  // follow are most likely the tail of the same frame; treating them as
  // single-byte commands would report volume/input/effect changes that never
  // happened. Discard until the line has been quiet for a moment.
  fpos_ = 0;
  if (quarantine) {
    arx_ = ARX_QUARANTINE;
    quarantine_since_ = now_;
    stats_.quarantines++;
  } else {
    arx_ = ARX_IDLE;
  }
  if (pending_ == OWNER_ESP && status_strikes_ < 255) status_strikes_++;
  clearPending();
  need_status_ = true;   // what we believe may now be stale
}

void Core::clearPending() {
  if (pending_ == OWNER_NONE) return;
  pending_ = OWNER_NONE;
  pending_echo_ = 0;
  guard_ = true;
  guard_since_ = now_;
}

void Core::parseStatus(const uint8_t* d, uint8_t len) {
  // main, rear, centre, sub, input(0..5), mute, effect for inputs 4 5 2 6 1 3,
  // digital status, 4 unknown, standby, unknown, auto standby
  static const uint8_t order[6] = {4, 5, 2, 6, 1, 3};
  bool valid = len >= 13 && d[0] <= MAX_LEVEL && d[1] <= MAX_LEVEL && d[2] <= MAX_LEVEL && d[3] <= MAX_LEVEL && d[4] <= 5;
  for (int i = 0; valid && i < 6; i++) valid = d[6 + i] <= 3;
  if (!valid) {
    stats_.status_invalid++;
    return;
  }

  bool diff = false;
  for (int ch = 0; ch < CH_COUNT; ch++) {
    if (st_.level[ch] != d[ch]) {
      st_.level[ch] = d[ch];
      diff = true;
    }
  }
  uint8_t input = (uint8_t)(d[4] + 1);
  if (st_.input != input) {
    st_.input = input;
    diff = true;
  }
  for (int i = 0; i < 6; i++) {
    uint8_t idx = (uint8_t)(order[i] - 1);
    if (st_.effect[idx] != d[6 + i]) {
      st_.effect[idx] = d[6 + i];
      diff = true;
    }
  }
  uint8_t dig = d[12];
  uint8_t stby = len >= 18 ? d[17] : st_.amp_standby;
  uint8_t autos = len >= 20 ? d[19] : st_.amp_auto_standby;
  bool raw_diff = st_.amp_digital != dig || st_.amp_standby != stby || st_.amp_auto_standby != autos;
  st_.amp_digital = dig;
  st_.amp_standby = stby;
  st_.amp_auto_standby = autos;

  if (st_.known && diff) {
    stats_.state_corrections++;
    io_.trace(TR_EVENT, EV_STATE_CORRECTED);
  }
  if (!st_.known || diff || raw_diff) changed();
  st_.known = true;
  need_status_ = false;
  status_strikes_ = 0;
  last_status_ok_ = now_;
  io_.trace(TR_EVENT, EV_RESYNC_DONE);
}

// ---------------------------------------------------------------- timers

void Core::timeouts() {
  if (arx_ == ARX_FRAME && since(last_amp_rx_) > cfg_.frame_byte_timeout_ms) {
    badFrame(EV_FRAME_TIMEOUT, false);   // e.g. a stray 0xAA with nothing behind it
  }
  if (arx_ == ARX_QUARANTINE &&
      (since(last_amp_rx_) >= cfg_.quarantine_idle_ms || since(quarantine_since_) >= cfg_.quarantine_max_ms)) {
    arx_ = ARX_IDLE;
  }
  if (pending_ != OWNER_NONE && arx_ != ARX_FRAME) {
    uint16_t limit = pending_ == OWNER_ESP ? cfg_.esp_reply_timeout_ms : cfg_.console_reply_timeout_ms;
    if (since(pending_since_) >= limit) {
      stats_.reply_timeouts++;
      io_.trace(TR_EVENT, EV_REPLY_TIMEOUT);
      if (pending_ == OWNER_ESP) {
        if (status_strikes_ < 255) status_strikes_++;
        need_status_ = true;
      }
      clearPending();
    }
  }
  if (guard_ && since(guard_since_) >= cfg_.post_frame_guard_ms) guard_ = false;
  if (ctrack_ != 0 && hold_count_ == 0 && since(last_con_rx_) > 100) {
    ctrack_ = 0;                          // console frame never finished
    stats_.console_frame_timeouts++;
  }
  if (await_ != AW_NONE && !await_resend_ && since(await_since_) >= cfg_.echo_timeout_ms) {
    stats_.echo_timeouts++;
    io_.trace(TR_EVENT, EV_ECHO_TIMEOUT);
    if (await_tries_ < cfg_.cmd_retries) {
      await_tries_++;
      await_resend_ = true;               // these commands are absolute, repeating them is harmless
    } else {
      awaitDone(false);
    }
  }
  if (cfg_.status_resync_ms != 0 && st_.known && since(last_status_ok_) >= cfg_.status_resync_ms) need_status_ = true;
}

// ---------------------------------------------------------------- our own commands

bool Core::canInject() const {
  return link_ == LINK_UP && !blocked() && hold_count_ == 0 && ctrack_ == 0 && arx_ == ARX_IDLE &&
         since(last_con_rx_) >= cfg_.inject_console_idle_ms;
}

void Core::inject(uint8_t b) {
  io_.ampWrite(&b, 1);
  stats_.bytes_injected++;
  io_.trace(TR_ESP_TO_AMP, b);
}

void Core::startAwait(AwaitKind k, uint8_t byte) {
  await_ = k;
  await_byte_ = byte;
  await_tries_ = 0;
  await_resend_ = false;
  await_since_ = now_;
  inject(byte);
}

void Core::awaitDone(bool ok) {
  AwaitKind k = await_;
  uint8_t byte = await_byte_;
  await_ = AW_NONE;
  await_tries_ = 0;
  await_resend_ = false;
  if (ok) {
    stats_.cmd_ok++;
  } else {
    stats_.cmd_failed++;
    io_.trace(TR_EVENT, EV_CMD_FAILED);
    need_status_ = true;
  }
  switch (k) {
    case AW_POWER:
      // leave a newer request (toggled again while we were waiting) in place
      if (want_power_ >= 0 && byte == (want_power_ ? CMD_SPEAKERS_ON : CMD_SPEAKERS_OFF)) want_power_ = -1;
      break;
    case AW_EFFECT:
      if (want_effect_ != FX_UNKNOWN && byte == effectToCommand((Effect)want_effect_)) want_effect_ = FX_UNKNOWN;
      break;
    case AW_SEQ_INPUT:
      seq_ = ok ? SEQ_EFFECT : SEQ_RESTORE;
      break;
    case AW_SEQ_EFFECT:
      seq_ = SEQ_RESTORE;
      break;
    default:
      break;
  }
}

void Core::failTarget(Channel ch) {
  target_[ch] = NO_LEVEL;
  strikes_[ch] = 0;
  stats_.cmd_failed++;
  io_.trace(TR_EVENT, EV_CMD_FAILED);
}

void Core::controller() {
  // Commands that could not be carried out in time are dropped, never applied
  // late (a volume change arriving ten seconds after the fact is a hazard).
  for (int ch = 0; ch < CH_COUNT; ch++) {
    bool in_sequence = (ch == CH_MAIN && seq_ != SEQ_NONE);
    if (target_[ch] != NO_LEVEL && !in_sequence && since(target_since_[ch]) >= cfg_.cmd_max_age_ms) failTarget((Channel)ch);
  }
  if (seq_ != SEQ_NONE && since(seq_since_) >= cfg_.cmd_max_age_ms) {
    // give up on the input change but put the volume back
    if (seq_ != SEQ_WAIT_STATUS) {
      target_[CH_MAIN] = seq_restore_;
      target_since_[CH_MAIN] = now_;
      strikes_[CH_MAIN] = 0;
    }
    seq_ = SEQ_NONE;
    stats_.cmd_failed++;
    io_.trace(TR_EVENT, EV_CMD_FAILED);
  }

  if (!canInject()) return;

  // 1. refresh our picture of the amp
  if (need_status_ && await_ == AW_NONE && inflight_ == 0 &&
      since(link_since_) >= cfg_.status_after_link_ms &&
      since(last_con_rx_) >= cfg_.status_console_idle_ms &&
      since(last_amp_rx_) >= cfg_.status_amp_idle_ms &&
      (!status_req_ever_ || since(last_status_req_) >= (status_strikes_ >= 3 ? 30000u : (uint32_t)cfg_.status_min_interval_ms))) {
    inject(CMD_READ_STATUS);
    pending_ = OWNER_ESP;
    pending_since_ = now_;
    pending_echo_ = 0;
    last_status_req_ = now_;
    status_req_ever_ = true;
    need_status_ = false;
    stats_.status_requests++;
    return;
  }

  // 2. one echo-acknowledged command at a time
  if (await_ != AW_NONE) {
    if (await_resend_) {
      await_resend_ = false;
      await_since_ = now_;
      inject(await_byte_);
    }
    return;
  }

  bool any_target = false;
  for (int ch = 0; ch < CH_COUNT; ch++) any_target = any_target || target_[ch] != NO_LEVEL;
  if (!any_target && want_power_ < 0 && want_effect_ == FX_UNKNOWN && seq_ == SEQ_NONE) return;

  if (idle_reset_due_) {
    idle_reset_due_ = false;
    inject(CMD_RESET_IDLE);     // counts as user activity for the amp's auto-standby timer
  }

  if (want_power_ >= 0 && inflight_ == 0) {
    startAwait(AW_POWER, want_power_ ? CMD_SPEAKERS_ON : CMD_SPEAKERS_OFF);
    return;
  }
  if (seq_ != SEQ_NONE) {
    runSequence();
    if (await_ != AW_NONE) return;
  }
  if (want_effect_ != FX_UNKNOWN && seq_ == SEQ_NONE && inflight_ == 0) {
    startAwait(AW_EFFECT, effectToCommand((Effect)want_effect_));
    return;
  }
  stepVolumes();
}

void Core::runSequence() {
  // Input change the way the console does it: volume to zero, select input,
  // select that input's effect, volume back.
  switch (seq_) {
    case SEQ_WAIT_STATUS:
      if (!st_.known) {
        need_status_ = true;
        if (since(seq_since_) >= cfg_.cmd_wait_status_ms) {
          seq_ = SEQ_NONE;
          stats_.cmd_failed++;
          io_.trace(TR_EVENT, EV_CMD_FAILED);
        }
        return;
      }
      if (st_.input == seq_input_) {
        seq_ = SEQ_NONE;
        stats_.cmd_ok++;
        return;
      }
      seq_restore_ = target_[CH_MAIN] != NO_LEVEL ? target_[CH_MAIN] : st_.level[CH_MAIN];
      seq_prev_fx_ = st_.currentEffect();
      target_[CH_MAIN] = 0;
      target_since_[CH_MAIN] = now_;
      strikes_[CH_MAIN] = 0;
      seq_ = SEQ_MUTE;
      return;
    case SEQ_MUTE:
      // stepVolumes() clears the target once level 0 is confirmed (or gives up)
      if (target_[CH_MAIN] != NO_LEVEL || inflight_ != 0) return;
      seq_ = SEQ_INPUT;
      startAwait(AW_SEQ_INPUT, inputToCommand(seq_input_));
      return;
    case SEQ_INPUT:
      return;   // waiting for the echo, see awaitDone()
    case SEQ_EFFECT: {
      if (st_.input != seq_input_) {   // a different input was requested meanwhile
        seq_ = SEQ_INPUT;
        startAwait(AW_SEQ_INPUT, inputToCommand(seq_input_));
        return;
      }
      uint8_t fx;
      if (cfg_.input_effect_mode == FX_MODE_LEGACY) {
        fx = (seq_input_ == 1 || seq_input_ == 2 || seq_input_ == 6) ? seq_prev_fx_ : (uint8_t)FX_NONE;
      } else {
        fx = st_.effect[seq_input_ - 1];
      }
      uint8_t cmd = fx <= FX_NONE ? effectToCommand((Effect)fx) : 0;
      if (cmd == 0) {
        seq_ = SEQ_RESTORE;
        return;
      }
      startAwait(AW_SEQ_EFFECT, cmd);
      return;
    }
    case SEQ_RESTORE:
      target_[CH_MAIN] = seq_restore_;
      target_since_[CH_MAIN] = now_;
      strikes_[CH_MAIN] = 0;
      seq_ = SEQ_NONE;
      return;
    default:
      return;
  }
}

void Core::stepVolumes() {
  // Closed loop: the level only changes when the amp echoes a step, and the
  // number of steps still needed is recomputed from that every time. A new
  // target simply replaces the old one, so commands arriving in quick
  // succession cannot overshoot.
  if (inflight_ > 0 && since(inflight_since_) >= cfg_.echo_timeout_ms) {
    // Echoes went missing: we no longer know whether the amp took the steps.
    stats_.echo_timeouts++;
    io_.trace(TR_EVENT, EV_ECHO_TIMEOUT);
    Channel ch;
    int dir;
    if (stepInfo(inflight_cmd_, ch, dir) && target_[ch] != NO_LEVEL && ++strikes_[ch] > cfg_.cmd_retries) failTarget(ch);
    inflight_ = 0;
    need_status_ = true;
    wait_status_ = true;       // read the real level back before stepping again
    return;
  }
  if (wait_status_) {
    if (!need_status_ && pending_ != OWNER_ESP) {
      wait_status_ = false;    // fresh status is in
    } else if (status_strikes_ >= 3) {
      for (int ch = 0; ch < CH_COUNT; ch++) {
        if (target_[ch] != NO_LEVEL) failTarget((Channel)ch);
      }
      wait_status_ = false;
      return;
    } else {
      return;
    }
  }

  static const Channel order[CH_COUNT] = {CH_MAIN, CH_SUB, CH_CENTER, CH_REAR};
  Channel ich = CH_MAIN;
  int idir = 0;
  bool flying = inflight_ > 0 && stepInfo(inflight_cmd_, ich, idir);

  for (int i = 0; i < CH_COUNT; i++) {
    Channel ch = order[i];
    if (target_[ch] == NO_LEVEL) continue;
    if (!st_.known) {
      need_status_ = true;
      if (since(target_since_[ch]) >= cfg_.cmd_wait_status_ms) failTarget(ch);
      return;
    }
    if (flying && ich != ch) return;                  // let the other channel's echoes come in first
    int projected = (int)st_.level[ch] + (flying ? idir * (int)inflight_ : 0);
    if (projected == (int)target_[ch]) {
      if (inflight_ != 0) return;                     // waiting for the last echoes
      target_[ch] = NO_LEVEL;
      strikes_[ch] = 0;
      stats_.cmd_ok++;
      continue;
    }
    int dir = (int)target_[ch] > projected ? +1 : -1;
    if (flying && idir != dir) return;                // went past the target: wait, then come back
    if (inflight_ >= cfg_.step_window) return;
    uint8_t cmd = stepCommand(ch, dir);
    inject(cmd);
    if (inflight_ == 0) inflight_since_ = now_;
    inflight_++;
    inflight_cmd_ = cmd;
    return;                                           // one step per poll
  }
}

void Core::updateBusy() {
  bool busy = seq_ != SEQ_NONE || await_ != AW_NONE || want_power_ >= 0 || want_effect_ != FX_UNKNOWN || inflight_ != 0;
  for (int ch = 0; ch < CH_COUNT; ch++) busy = busy || target_[ch] != NO_LEVEL;
  if (busy != st_.busy) {
    st_.busy = busy;
    changed();
  }
}

// ---------------------------------------------------------------- public commands

void Core::applyLevel(Channel ch, uint8_t level) {
  if (ch == CH_MAIN && seq_ != SEQ_NONE && seq_ != SEQ_WAIT_STATUS) {
    seq_restore_ = level;        // takes effect when the input change finishes
    return;
  }
  target_[ch] = level;
  strikes_[ch] = 0;
  target_since_[ch] = now_;
  idle_reset_due_ = true;
  if (!st_.known) need_status_ = true;
}

bool Core::setLevel(Channel ch, uint8_t level) {
  if (link_ != LINK_UP || ch >= CH_COUNT || level > MAX_LEVEL) {
    stats_.cmd_rejected++;
    return false;
  }
  now_ = io_.millis();
  if (ch == CH_MAIN && mute_restore_ != NO_LEVEL && level > 0) {
    mute_restore_ = NO_LEVEL;    // an explicit volume ends the mute
    st_.muted = false;
    changed();
  }
  applyLevel(ch, level);
  return true;
}

bool Core::setInput(uint8_t input) {
  if (link_ != LINK_UP || input < 1 || input > 6) {
    stats_.cmd_rejected++;
    return false;
  }
  now_ = io_.millis();
  if (seq_ == SEQ_NONE) {
    if (st_.known && st_.input == input) return true;   // already there
    seq_ = SEQ_WAIT_STATUS;
    seq_since_ = now_;
    idle_reset_due_ = true;
    if (!st_.known) need_status_ = true;
  }
  seq_input_ = input;
  return true;
}

bool Core::setEffect(Effect fx) {
  if (link_ != LINK_UP || fx > FX_NONE) {
    stats_.cmd_rejected++;
    return false;
  }
  if (st_.known && seq_ == SEQ_NONE && st_.currentEffect() == fx) return true;
  want_effect_ = fx;
  idle_reset_due_ = true;
  return true;
}

bool Core::setPower(bool on) {
  if (link_ != LINK_UP) {
    stats_.cmd_rejected++;
    return false;
  }
  want_power_ = on ? 1 : 0;
  idle_reset_due_ = true;
  return true;
}

bool Core::setMute(bool on) {
  if (link_ != LINK_UP || !st_.known) {
    stats_.cmd_rejected++;
    return false;
  }
  now_ = io_.millis();
  if (on) {
    if (mute_restore_ != NO_LEVEL) return true;
    uint8_t cur = st_.level[CH_MAIN];
    if (seq_ != SEQ_NONE && seq_ != SEQ_WAIT_STATUS) cur = seq_restore_;
    else if (target_[CH_MAIN] != NO_LEVEL) cur = target_[CH_MAIN];
    if (cur == 0) return true;   // nothing to remember
    mute_restore_ = cur;
    st_.muted = true;
    changed();
    applyLevel(CH_MAIN, 0);
  } else {
    if (mute_restore_ == NO_LEVEL) return true;
    uint8_t lvl = mute_restore_;
    mute_restore_ = NO_LEVEL;
    st_.muted = false;
    changed();
    applyLevel(CH_MAIN, lvl);
  }
  return true;
}

void Core::requestStatus() {
  need_status_ = true;
}

}  // namespace z906
