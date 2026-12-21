// Z906 console <-> amplifier proxy and state tracker.
//
// Portable C++ with no Arduino dependencies, so the same code runs on the
// ESP32 and in the host-side simulator under test/.
//
// Protocol reference: https://github.com/nomis/logitech-z906/blob/main/protocol.rst
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace z906 {

// ---- single-byte commands (console -> amp, echoed amp -> console) ----
enum : uint8_t {
  CMD_INPUT_1 = 0x02, CMD_INPUT_2 = 0x05, CMD_INPUT_3 = 0x03,
  CMD_INPUT_4 = 0x04, CMD_INPUT_5 = 0x06, CMD_INPUT_6 = 0x07,
  CMD_MAIN_UP = 0x08, CMD_MAIN_DOWN = 0x09,
  CMD_SUB_UP = 0x0A, CMD_SUB_DOWN = 0x0B,
  CMD_CENTER_UP = 0x0C, CMD_CENTER_DOWN = 0x0D,
  CMD_REAR_UP = 0x0E, CMD_REAR_DOWN = 0x0F,
  CMD_SPEAKERS_OFF = 0x10,   // sent twice by the console for "headphones connected"
  CMD_SPEAKERS_ON = 0x11,    // sent twice by the console at power on
  CMD_FX_3D = 0x14, CMD_FX_4_1 = 0x15, CMD_FX_2_1 = 0x16, CMD_FX_NONE = 0x35,
  CMD_DECODE_FIRST = 0x17, CMD_DECODE_LAST = 0x1F,   // amp -> console only
  CMD_READ_TEMPERATURE = 0x25, CMD_READ_INPUT_VOLUME = 0x2F,
  CMD_RESET_IDLE = 0x30, CMD_READ_IDLE = 0x31, CMD_READ_STATUS = 0x34,
  CMD_FRAME = 0xAA,          // start of a multi-byte message
};
enum : uint8_t { FRAME_STATUS = 0x0A };

enum Channel : uint8_t { CH_MAIN = 0, CH_REAR = 1, CH_CENTER = 2, CH_SUB = 3, CH_COUNT = 4 };
enum Effect : uint8_t { FX_3D = 0, FX_2_1 = 1, FX_4_1 = 2, FX_NONE = 3, FX_UNKNOWN = 0xFF };
enum InputEffectMode : uint8_t {
  FX_MODE_STORED = 0,   // on input change send the effect the amp has stored for that input (what the console does)
  FX_MODE_LEGACY = 1,   // v1.x behaviour: carry the current effect to inputs 1/2/6, "None" on 3/4/5
};

const uint8_t MAX_LEVEL = 43;
const uint8_t NO_LEVEL = 0xFF;

uint8_t inputToCommand(uint8_t input);       // 1..6 -> select byte, 0 if invalid
uint8_t commandToInput(uint8_t cmd);         // select byte -> 1..6, 0 if not an input command
uint8_t effectToCommand(Effect fx);
uint8_t frameChecksum(const uint8_t* fromType, size_t n);   // value that makes the sum zero
uint8_t percentToLevel(int percent);
uint8_t levelToPercent(uint8_t level);

// trace record kinds (for the on-device traffic log)
enum Trace : uint8_t {
  TR_CON_TO_AMP = 0,    // console byte forwarded to the amp
  TR_AMP_TO_CON = 1,    // amp byte forwarded to the console
  TR_ESP_TO_AMP = 2,    // byte injected by this firmware
  TR_AMP_SWALLOWED = 3, // amp reply to our own request, not shown to the console
  TR_AMP_DROPPED = 4,   // amp byte discarded (bad frame / resync / link down)
  TR_CON_DROPPED = 5,   // console byte discarded (link down)
  TR_EVENT = 6,         // value = Event
};
enum Event : uint8_t {
  EV_LINK_UP = 1, EV_LINK_DOWN = 2, EV_FRAME_OK = 3, EV_FRAME_BAD_CHECKSUM = 4,
  EV_FRAME_TIMEOUT = 5, EV_FRAME_BAD_LENGTH = 6, EV_REPLY_TIMEOUT = 7,
  EV_ECHO_TIMEOUT = 8, EV_CMD_FAILED = 9, EV_STATE_CORRECTED = 10, EV_RESYNC_DONE = 11,
};

// Hardware abstraction. All calls come from the thread that calls Core::poll().
struct Io {
  virtual ~Io() {}
  virtual uint32_t millis() = 0;
  virtual int ampAvailable() = 0;
  virtual int ampRead() = 0;
  virtual void ampWrite(const uint8_t* p, size_t n) = 0;
  virtual int consoleAvailable() = 0;
  virtual int consoleRead() = 0;
  virtual void consoleWrite(const uint8_t* p, size_t n) = 0;
  virtual void trace(uint8_t kind, uint8_t value) { (void)kind; (void)value; }
};

struct Config {
  // link detection (the caller samples the sense pins and passes one bool per poll)
  uint16_t link_up_ms = 20;            // signals must be good this long before traffic is processed (bytes are kept, not dropped)
  uint8_t link_down_samples = 3;       // consecutive bad polls before the link is declared down
  uint16_t power_off_after_down_ms = 2000;  // link down this long = console really off, speakers are off too
  // multi-byte replies
  uint16_t console_reply_timeout_ms = 500;  // max time console traffic is held back waiting for an amp reply
  uint16_t esp_reply_timeout_ms = 200;      // same, for our own requests
  uint16_t frame_byte_timeout_ms = 60;      // max gap inside a frame
  uint16_t post_frame_guard_ms = 5;         // quiet time after a reply before anything else is sent to the amp
  uint8_t max_frame_data = 60;              // longest frame payload accepted (status = 20)
  uint16_t quarantine_idle_ms = 30;         // after a corrupt frame: discard amp bytes until the line is quiet this long
  uint16_t quarantine_max_ms = 250;
  bool forward_bad_frames = false;          // pass frames with a bad checksum on to the console
  bool swallow_own_replies = true;          // do not show the console replies to requests it did not make
  // our own traffic
  uint16_t inject_console_idle_ms = 30;     // console must be quiet this long before we send a command
  uint16_t status_console_idle_ms = 150;    // ... and this long before we request status
  uint16_t status_amp_idle_ms = 30;
  uint16_t status_after_link_ms = 400;      // wait for the console's power-on burst
  uint16_t status_min_interval_ms = 1000;
  uint32_t status_resync_ms = 0;            // periodic status refresh, 0 = only when something looked wrong
  uint16_t echo_timeout_ms = 300;
  uint8_t step_window = 4;                  // volume steps in flight at once
  uint8_t cmd_retries = 2;
  uint16_t cmd_wait_status_ms = 3000;       // how long a command waits for the first status frame
  uint16_t cmd_max_age_ms = 8000;           // a command that could not be carried out by then is dropped, never applied late
  InputEffectMode input_effect_mode = FX_MODE_STORED;
};

struct State {
  bool link_up = false;
  bool known = false;              // a valid status frame has been seen; levels/input/effects are real
  uint8_t level[CH_COUNT] = {0, 0, 0, 0};
  uint8_t input = 0;               // 1..6, 0 = unknown
  uint8_t effect[6] = {FX_UNKNOWN, FX_UNKNOWN, FX_UNKNOWN, FX_UNKNOWN, FX_UNKNOWN, FX_UNKNOWN};  // per input
  int8_t power = -1;               // speakers: -1 unknown, 0 off, 1 on
  bool muted = false;              // mute applied by this firmware (volume parked at 0)
  uint8_t decode = 0;              // last decode-state byte from the amp (0x17..0x1F), 0 = none seen
  uint8_t amp_digital = 0;         // raw fields of the last status frame
  uint8_t amp_standby = 0;
  uint8_t amp_auto_standby = 0;
  bool busy = false;               // a command from us is in progress
  Effect currentEffect() const { return (input >= 1 && input <= 6) ? (Effect)effect[input - 1] : FX_UNKNOWN; }
};

struct Stats {
  uint32_t bytes_con_to_amp = 0, bytes_amp_to_con = 0, bytes_injected = 0;
  uint32_t frames_ok = 0, frames_swallowed = 0;
  uint32_t checksum_errors = 0, frame_timeouts = 0, frame_length_errors = 0, status_invalid = 0;
  uint32_t reply_timeouts = 0, quarantines = 0;
  uint32_t dropped_amp = 0, dropped_console = 0;
  uint32_t link_ups = 0, link_downs = 0;
  uint32_t status_requests = 0, state_corrections = 0;
  uint32_t cmd_ok = 0, cmd_failed = 0, cmd_rejected = 0, echo_timeouts = 0;
  uint32_t hold_overflows = 0, console_frames = 0, console_frame_timeouts = 0;
  uint16_t hold_max = 0;
};

class Core {
public:
  Core(Io& io, const Config& cfg);

  // Call about once per millisecond. link_signal_ok = the sense pins say the
  // console is present, powered and the amp is not booting.
  void poll(bool link_signal_ok);

  // Commands. Return false if they cannot be accepted (link down, bad value).
  bool setLevel(Channel ch, uint8_t level);   // 0..43
  bool setInput(uint8_t input);               // 1..6
  bool setEffect(Effect fx);
  bool setPower(bool on);
  bool setMute(bool on);
  void requestStatus();                       // refresh state from the amp (reply is not shown to the console)

  const State& state() const { return st_; }
  const Stats& stats() const { return stats_; }
  uint32_t changeCounter() const { return change_; }   // increments whenever state() changes

private:
  enum LinkState : uint8_t { LINK_DOWN, LINK_SETTLING, LINK_UP };
  enum AmpRx : uint8_t { ARX_IDLE, ARX_FRAME, ARX_QUARANTINE };
  enum Owner : uint8_t { OWNER_NONE, OWNER_CONSOLE, OWNER_ESP };
  enum SeqState : uint8_t { SEQ_NONE, SEQ_WAIT_STATUS, SEQ_MUTE, SEQ_INPUT, SEQ_EFFECT, SEQ_RESTORE };
  enum AwaitKind : uint8_t { AW_NONE, AW_POWER, AW_INPUT, AW_EFFECT, AW_SEQ_INPUT, AW_SEQ_EFFECT };

  Io& io_;
  Config cfg_;
  State st_;
  Stats stats_;
  uint32_t change_ = 0;
  uint32_t now_ = 0;

  // link
  LinkState link_ = LINK_DOWN;
  uint32_t link_since_ = 0;
  uint8_t bad_samples_ = 0;
  bool down_power_pending_ = false;

  // amp receive
  AmpRx arx_ = ARX_IDLE;
  uint8_t fbuf_[64];
  uint8_t fpos_ = 0;
  uint32_t last_amp_rx_ = 0, quarantine_since_ = 0;
  uint8_t prev_single_ = 0;

  // pending multi-byte reply
  Owner pending_ = OWNER_NONE;
  uint32_t pending_since_ = 0;
  uint8_t pending_echo_ = 0;       // single-byte echo that precedes the frame (0 = none)
  bool guard_ = false;
  uint32_t guard_since_ = 0;

  // console -> amp
  uint8_t hold_[256];
  uint16_t hold_head_ = 0, hold_count_ = 0;
  uint32_t last_con_rx_ = 0;
  uint8_t ctrack_ = 0;             // 0 idle, 1 expect type, 2 expect length, 3 in payload
  uint16_t ctrack_left_ = 0;
  uint32_t ctrack_since_ = 0;

  // status requests
  bool need_status_ = false;
  uint32_t last_status_req_ = 0, last_status_ok_ = 0;
  bool status_req_ever_ = false;
  uint8_t status_strikes_ = 0;

  // commands
  uint8_t target_[CH_COUNT];
  uint8_t strikes_[CH_COUNT];
  uint32_t target_since_[CH_COUNT];
  uint8_t inflight_ = 0, inflight_cmd_ = 0;
  uint32_t inflight_since_ = 0;
  bool idle_reset_due_ = false;

  int8_t want_power_ = -1;
  uint8_t want_effect_ = FX_UNKNOWN;
  AwaitKind await_ = AW_NONE;
  uint8_t await_byte_ = 0, await_tries_ = 0;
  bool await_resend_ = false;
  uint32_t await_since_ = 0;
  bool wait_status_ = false;       // volume stepping paused until a fresh status frame arrives

  SeqState seq_ = SEQ_NONE;
  uint8_t seq_input_ = 0, seq_restore_ = 0, seq_prev_fx_ = FX_UNKNOWN;
  uint32_t seq_since_ = 0;

  uint8_t mute_restore_ = NO_LEVEL;

  // helpers
  void changed() { change_++; }
  uint32_t since(uint32_t t) const { return now_ - t; }
  void linkUp();
  void linkDown();
  void drainDiscard();
  void readConsole();
  void readAmp();
  void onAmpByte(uint8_t b);
  void onAmpSingle(uint8_t b);
  void finishFrame();
  void parseStatus(const uint8_t* d, uint8_t len);
  void badFrame(uint8_t event, bool quarantine);
  void applyLevel(Channel ch, uint8_t level);
  void failTarget(Channel ch);
  void clearPending();
  void timeouts();
  void pumpConsole();
  void trackConsoleByte(uint8_t b);
  bool blocked() const { return pending_ != OWNER_NONE || guard_; }
  bool canInject() const;
  void inject(uint8_t b);
  void controller();
  void stepVolumes();
  void runSequence();
  void startAwait(AwaitKind k, uint8_t byte);
  void awaitDone(bool ok);
  void cancelCommands();
  void updateBusy();
  static bool stepInfo(uint8_t cmd, Channel& ch, int& dir);
  static uint8_t stepCommand(Channel ch, int dir);
};

}  // namespace z906
