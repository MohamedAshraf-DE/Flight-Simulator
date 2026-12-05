#include "music.h"

#include <SDL.h>
#include <SDL_mixer.h>

#include <algorithm>
#include <cstdio>
#include <vector>

#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"

namespace music
{

struct Player::Decoder {
  drmp3 mp3{};
  std::vector<int16_t> scratch;  // mono -> stereo conversion
};

Player::Player() = default;
Player::~Player() { shutdown(); }

namespace
{

bool file_exists(const std::string& path)
{
  SDL_RWops* f = SDL_RWFromFile(path.c_str(), "rb");
  if (!f) return false;
  SDL_RWclose(f);
  return true;
}

// assets are loaded relative to the working directory; fall back to the executable's directory
std::string locate(const std::string& relative_path)
{
  if (file_exists(relative_path)) return relative_path;
  if (char* base = SDL_GetBasePath()) {
    std::string p = std::string(base) + relative_path;
    SDL_free(base);
    if (file_exists(p)) return p;
  }
  return {};
}

}  // namespace

bool Player::start(const std::string& relative_path)
{
  shutdown();

  const std::string path = locate(relative_path);
  if (path.empty()) {
    std::printf("music: '%s' not found, continuing without music\n", relative_path.c_str());
    return false;
  }

  m_decoder = new Decoder();
  if (!drmp3_init_file(&m_decoder->mp3, path.c_str(), nullptr)) {
    std::printf("music: '%s' is not a readable MP3 file, continuing without music\n", path.c_str());
    delete m_decoder;
    m_decoder = nullptr;
    return false;
  }
  m_rate = static_cast<int>(m_decoder->mp3.sampleRate);
  m_channels = static_cast<int>(m_decoder->mp3.channels);
  m_length_frames = drmp3_get_pcm_frame_count(&m_decoder->mp3);
  if (m_rate <= 0 || m_channels < 1 || m_channels > 2 || m_length_frames == 0 ||
      !drmp3_seek_to_pcm_frame(&m_decoder->mp3, 0)) {
    std::printf("music: unsupported MP3 layout in '%s', continuing without music\n", path.c_str());
    shutdown();
    return false;
  }

  if (SDL_WasInit(SDL_INIT_AUDIO) == 0 && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
    std::printf("music: audio subsystem unavailable (%s), continuing without music\n", SDL_GetError());
    shutdown();
    return false;
  }
  // stereo 16 bit at the file's sample rate; SDL converts to whatever the device needs
  if (Mix_OpenAudioDevice(m_rate, AUDIO_S16SYS, 2, 2048, nullptr, 0) != 0) {
    std::printf("music: cannot open audio device (%s), continuing without music\n", Mix_GetError());
    shutdown();
    return false;
  }
  m_audio_open = true;

  m_cursor = 0;
  m_loops = 0;
  m_reported_loops = 0;
  m_gain = 0.0f;
  m_frames_played = 0;
  m_playing = true;
  m_target_gain = m_muted ? 0.0f : m_volume / 100.0f;
  Mix_HookMusic(&Player::hook, this);

  int device_rate = 0, device_channels = 0;
  Uint16 format = 0;
  Mix_QuerySpec(&device_rate, &format, &device_channels);
  const SDL_version* mixer = Mix_Linked_Version();
  std::printf(
      "music: playing '%s' (MP3 %d Hz %d ch, %.2f s) via SDL2_mixer %d.%d.%d, %d%% volume, %.0f s fade-in, "
      "looping\n",
      path.c_str(), m_rate, m_channels, length_seconds(), mixer->major, mixer->minor, mixer->patch, m_volume,
      fade_in_seconds);
  std::fflush(stdout);
  return true;
}

void Player::hook(void* user, uint8_t* stream, int len)
{
  static_cast<Player*>(user)->mix(reinterpret_cast<int16_t*>(stream), len / static_cast<int>(2 * sizeof(int16_t)));
}

void Player::mix(int16_t* out, int frames)
{
  const int64_t seek_to = m_seek_request.exchange(-1);
  if (seek_to >= 0 && drmp3_seek_to_pcm_frame(&m_decoder->mp3, static_cast<drmp3_uint64>(seek_to))) m_cursor = seek_to;

  // decode, wrapping around to the start of the file at the end
  int done = 0, empty_reads = 0;
  while (done < frames) {
    drmp3_uint64 n;
    if (m_channels == 2) {
      n = drmp3_read_pcm_frames_s16(&m_decoder->mp3, frames - done, out + done * 2);
    } else {
      m_decoder->scratch.resize(frames - done);
      n = drmp3_read_pcm_frames_s16(&m_decoder->mp3, frames - done, m_decoder->scratch.data());
      for (drmp3_uint64 i = 0; i < n; i++) out[(done + i) * 2] = out[(done + i) * 2 + 1] = m_decoder->scratch[i];
    }
    if (n == 0) {
      // end of the file: loop. Two empty reads in a row means the stream is broken: output silence.
      if (++empty_reads > 1 || !drmp3_seek_to_pcm_frame(&m_decoder->mp3, 0)) {
        std::fill(out + done * 2, out + frames * 2, int16_t(0));
        break;
      }
      m_cursor = 0;
      m_loops++;
      continue;
    }
    empty_reads = 0;
    done += static_cast<int>(n);
    m_cursor += n;
  }

  // gain: smoothstep fade-in over the first two seconds x volume / mute, ramped over ~30 ms to avoid clicks
  const float target = m_target_gain.load();
  const float ramp = 1.0f / (0.03f * m_rate);
  const uint64_t fade_frames = static_cast<uint64_t>(fade_in_seconds * m_rate);
  for (int i = 0; i < frames; i++) {
    if (m_gain < target)
      m_gain = std::min(m_gain + ramp, target);
    else if (m_gain > target)
      m_gain = std::max(m_gain - ramp, target);
    float fade = 1.0f;
    if (m_frames_played < fade_frames) {
      const float t = static_cast<float>(m_frames_played) / fade_frames;
      fade = t * t * (3.0f - 2.0f * t);
      m_frames_played++;
    }
    const float g = m_gain * fade;
    for (int c = 0; c < 2; c++) {
      const float s = out[i * 2 + c] * g;
      out[i * 2 + c] = static_cast<int16_t>(std::clamp(s, -32768.0f, 32767.0f));
    }
  }
}

void Player::update()
{
  if (!m_playing) return;
  const int loops = m_loops.load();
  if (loops != m_reported_loops) {
    m_reported_loops = loops;
    std::printf("music: loop %d, restarted from the beginning of the trimmed track (now at %.2f s of %.2f s)\n", loops,
                position_seconds(), length_seconds());
    std::fflush(stdout);
  }
}

void Player::seek(double seconds)
{
  if (!m_playing) return;
  const double frame = std::clamp(seconds * m_rate, 0.0, double(m_length_frames > 0 ? m_length_frames - 1 : 0));
  m_seek_request = static_cast<int64_t>(frame);
}

double Player::position_seconds() const { return m_rate ? double(m_cursor.load()) / m_rate : 0.0; }

void Player::toggle_mute()
{
  m_muted = !m_muted;
  apply_volume();
}

void Player::change_volume(int delta_percent)
{
  m_volume = std::clamp(m_volume + delta_percent, 0, 100);
  m_muted = false;
  apply_volume();
}

const char* Player::status() const
{
  if (!m_playing)
    std::snprintf(m_status, sizeof(m_status), "MUSIC UNAVAILABLE");
  else if (m_muted)
    std::snprintf(m_status, sizeof(m_status), "MUSIC MUTED");
  else
    std::snprintf(m_status, sizeof(m_status), "MUSIC VOLUME %d%%", m_volume);
  return m_status;
}

void Player::apply_volume()
{
  m_target_gain = m_muted ? 0.0f : m_volume / 100.0f;
  if (m_playing && m_audio_open) {
    std::printf("music: %s\n", status());
    std::fflush(stdout);
  }
}

void Player::shutdown()
{
  if (m_audio_open) {
    Mix_HookMusic(nullptr, nullptr);  // waits for the audio callback to finish
    Mix_CloseAudio();
    m_audio_open = false;
  }
  if (m_decoder) {
    drmp3_uninit(&m_decoder->mp3);
    delete m_decoder;
    m_decoder = nullptr;
  }
  m_playing = false;
}

}  // namespace music
