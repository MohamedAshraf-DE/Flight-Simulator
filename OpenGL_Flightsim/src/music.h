#pragma once

// Background music.
//
// Streams assets/music/background.mp3 (a local, git-ignored file) through SDL2_mixer, fades it in over two
// seconds at start-up and loops it indefinitely. The file is already trimmed to the part of the song that should
// play, so looping the whole file never replays the cut intro.
//
// The vcpkg SDL2_mixer build has no MP3 backend (only Ogg Vorbis / WavPack), so the MP3 is decoded here with
// dr_mp3 (public domain, src/dr_mp3.h) and fed to SDL2_mixer's music stream with Mix_HookMusic. Looping is
// sample-accurate (the LAME encoder delay / padding is skipped), and fade, volume and mute are applied in the
// audio callback with short ramps, so there are no clicks.
//
// Everything fails soft: a missing file, an undecodable file or no audio device only prints a message and the
// simulator runs silently.

#include <atomic>
#include <cstdint>
#include <string>

namespace music
{

class Player
{
 public:
  static constexpr float fade_in_seconds = 2.0f;
  static constexpr int default_volume = 65;  // percent
  static constexpr int volume_step = 5;      // percent per F3 / F4 press

  Player();
  Player(const Player&) = delete;
  Player& operator=(const Player&) = delete;
  ~Player();

  // opens the audio device and starts playback; returns false (and stays silent) on any failure
  bool start(const std::string& relative_path);

  // call once per frame on the main thread: reports loop restarts on the console
  void update();

  bool available() const { return m_playing; }
  bool muted() const { return m_muted; }
  int volume() const { return m_volume; }
  double position_seconds() const;  // position in the (trimmed) file
  double length_seconds() const { return m_rate ? double(m_length_frames) / m_rate : 0.0; }
  int loops() const { return m_loops.load(); }
  void seek(double seconds);  // jump within the trimmed track (applied by the audio thread)

  void toggle_mute();                     // F2
  void change_volume(int delta_percent);  // F3 / F4, clamped to 0..100; also unmutes
  const char* status() const;             // short on-screen message for the last change

  void shutdown();

 private:
  struct Decoder;  // dr_mp3 state, kept out of this header

  Decoder* m_decoder = nullptr;
  bool m_audio_open = false, m_playing = false, m_muted = false;
  int m_volume = default_volume;
  int m_rate = 0, m_channels = 0;
  uint64_t m_length_frames = 0;
  int m_reported_loops = 0;
  mutable char m_status[32] = {};

  // shared with the audio thread
  std::atomic<float> m_target_gain{0.0f};
  std::atomic<uint64_t> m_cursor{0};  // current frame in the file
  std::atomic<int> m_loops{0};
  std::atomic<int64_t> m_seek_request{-1};  // frame index, -1 = none
  float m_gain = 0.0f;                      // audio thread only: smoothed gain
  uint64_t m_frames_played = 0;             // audio thread only: for the fade-in

  void apply_volume();
  void mix(int16_t* out, int frames);  // audio thread
  static void hook(void* user, uint8_t* stream, int len);
};

}  // namespace music
