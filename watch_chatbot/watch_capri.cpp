#include "watch_app.h"
#include <math.h>

namespace {
constexpr int FrameSamples = 256;
constexpr int Bands = 12;
constexpr int MaxFrames = 128;
constexpr int MinFrames = 26;
constexpr int TemplateCount = 3;
constexpr int EndSilenceFrames = 13;
constexpr uint16_t ProfileVersion = 1;
constexpr uint32_t EnrollmentTimeoutMs = 25000;
constexpr uint32_t CommandWaitMs = 3200;
constexpr uint32_t CommandMaxMs = 8500;
constexpr uint32_t CommandSilenceMs = 750;
constexpr float BestMatchThreshold = 5.5f;
constexpr float SecondMatchThreshold = 7.0f;

struct SpeechFrame {
  int8_t band[Bands];
};

struct Utterance {
  uint16_t count;
  SpeechFrame frames[MaxFrames];
};

struct Profile {
  uint16_t version;
  Utterance samples[TemplateCount];
};

Profile profile;
Profile training;
Utterance candidate;
int trainingCount = 0;
bool enrolled = false;
bool armed = false;
bool enrolling = false;
bool ownsMic = false;
bool recordingCommand = false;
bool tablesReady = false;
bool segmentTooLong = false;
int warmFrames = 0;
int trailingSilence = 0;
uint32_t listenRetryAt = 0;
uint32_t enrollmentStarted = 0;
uint32_t commandStarted = 0;
uint32_t commandLastVoice = 0;
uint32_t candidateVoiceMs = 0;
float noiseFloor = 45;
float commandNoiseFloor = 45;
float window[FrameSamples];
float twiddleReal[FrameSamples / 2];
float twiddleImag[FrameSamples / 2];
float spectrumReal[FrameSamples];
float spectrumImag[FrameSamples];
int16_t input[FrameSamples * 2];
float paths[2][MaxFrames + 1];

void resetSegment() {
  candidate.count = 0;
  trailingSilence = 0;
  segmentTooLong = false;
}

float energy(const int16_t* samples, int count, int stride) {
  float total = 0;
  float squares = 0;
  for (int i = 0; i < count; ++i) {
    const float sample = samples[i * stride];
    total += sample;
    squares += sample * sample;
  }
  const float mean = total / count;
  return sqrtf(fmaxf(0.0f, squares / count - mean * mean));
}

void prepareTables() {
  if (tablesReady) return;
  for (int i = 0; i < FrameSamples; ++i) {
    window[i] = 0.5f - 0.5f * cosf(2.0f * PI * i / (FrameSamples - 1));
  }
  for (int i = 0; i < FrameSamples / 2; ++i) {
    const float angle = -2.0f * PI * i / FrameSamples;
    twiddleReal[i] = cosf(angle);
    twiddleImag[i] = sinf(angle);
  }
  tablesReady = true;
}

SpeechFrame features(int channel, int stride) {
  int reversed = 0;
  float previous = input[channel];
  for (int i = 0; i < FrameSamples; ++i) {
    const float current = input[i * stride + channel];
    spectrumReal[reversed] = (current - 0.94f * previous) * window[i] / 32768.0f;
    spectrumImag[reversed] = 0;
    previous = current;
    int bit = FrameSamples / 2;
    while (bit && (reversed & bit)) {
      reversed ^= bit;
      bit >>= 1;
    }
    reversed ^= bit;
  }
  for (int length = 2; length <= FrameSamples; length *= 2) {
    for (int start = 0; start < FrameSamples; start += length) {
      for (int offset = 0; offset < length / 2; ++offset) {
        const int a = start + offset;
        const int b = a + length / 2;
        const int t = offset * FrameSamples / length;
        const float real = spectrumReal[b] * twiddleReal[t] - spectrumImag[b] * twiddleImag[t];
        const float imag = spectrumReal[b] * twiddleImag[t] + spectrumImag[b] * twiddleReal[t];
        spectrumReal[b] = spectrumReal[a] - real;
        spectrumImag[b] = spectrumImag[a] - imag;
        spectrumReal[a] += real;
        spectrumImag[a] += imag;
      }
    }
  }

  // Bin centres approximate a mel filter bank at 16 kHz.
  static const int edges[] = {2, 4, 6, 8, 11, 15, 20, 26, 34, 44, 57, 72, 92, 124};
  float logBands[Bands];
  float mean = 0;
  for (int band = 0; band < Bands; ++band) {
    const int low = edges[band], centre = edges[band + 1], high = edges[band + 2];
    float power = 0;
    for (int bin = low + 1; bin < high; ++bin) {
      const float weight = bin < centre ? float(bin - low) / (centre - low)
                                        : float(high - bin) / (high - centre);
      power += weight * (spectrumReal[bin] * spectrumReal[bin] + spectrumImag[bin] * spectrumImag[bin]);
    }
    logBands[band] = logf(0.000001f + power / (high - low));
    mean += logBands[band] / Bands;
  }
  SpeechFrame frame;
  for (int band = 0; band < Bands; ++band) {
    frame.band[band] = int8_t(constrain(lroundf((logBands[band] - mean) * 9), -100L, 100L));
  }
  return frame;
}

float distance(const Utterance& first, const Utterance& second) {
  const int a = first.count, b = second.count;
  constexpr float NoMatch = 10000;
  if (a < MinFrames || b < MinFrames || a * 10 < b * 6 || b * 10 < a * 6) return NoMatch;
  for (int j = 0; j <= b; ++j) paths[0][j] = j == 0 ? 0 : NoMatch;
  for (int i = 1; i <= a; ++i) {
    float* previous = paths[(i - 1) % 2];
    float* current = paths[i % 2];
    for (int j = 0; j <= b; ++j) current[j] = NoMatch;
    const int aligned = i * b / a;
    for (int j = max(1, aligned - 15); j <= min(b, aligned + 15); ++j) {
      int difference = 0;
      for (int band = 0; band < Bands; ++band) {
        difference += abs(int(first.frames[i - 1].band[band]) - int(second.frames[j - 1].band[band]));
      }
      const float cost = float(difference) / Bands;
      current[j] = fminf(previous[j - 1] + 2 * cost,
                         fminf(previous[j], current[j - 1]) + cost + 2);
    }
  }
  return paths[a % 2][b] / (a + b);
}

void saveEnabled() {
  Preferences store;
  if (store.begin("capri-wake", false)) {
    store.putBool("enabled", armed);
    store.end();
  }
}

void trainingPrompt() {
  markUserInteraction();
  setStatusMessage("Di Oye Capri (" + String(trainingCount + 1) + "/3)", uiColorAccentBlue());
}

void enrolUtterance() {
  if (trainingCount > 0 && distance(candidate, training.samples[0]) > 15.0f) {
    setStatusMessage("Repite Oye Capri (" + String(trainingCount + 1) + "/3)", RGB565_YELLOW);
    return;
  }
  training.samples[trainingCount++] = candidate;
  enrollmentStarted = millis();
  if (trainingCount < TemplateCount) {
    trainingPrompt();
    return;
  }

  training.version = ProfileVersion;
  Preferences store;
  bool saved = false;
  if (store.begin("capri-wake", false)) {
    saved = store.putBytes("profile", &training, sizeof(training)) == sizeof(training);
    store.end();
  }
  enrolling = false;
  if (!saved) {
    setStatusMessage("No se pudo guardar Capri", RGB565_RED);
    return;
  }
  profile = training;
  enrolled = true;
  armed = true;
  saveEnabled();
  setStatusMessage("Oye Capri activado", uiColorAccentBlue());
}

bool matchesProfile() {
  float best = 10000;
  float second = best;
  for (const auto& sample : profile.samples) {
    const float score = distance(candidate, sample);
    if (score < best) {
      second = best;
      best = score;
    } else if (score < second) {
      second = score;
    }
  }
  USBSerial.printf("Capri DTW: %.1f / %.1f (%u cuadros)\n", best, second, unsigned(candidate.count));
  return best <= BestMatchThreshold && second <= SecondMatchThreshold;
}

void startVoiceCommand() {
  ownsMic = false;  // Transfer the existing microphone session to the recorder.
  commandNoiseFloor = noiseFloor;
  uiMode = UI_MODE_CHAT;
  unlockScreen();
  startRecording(true);
  if (appState != STATE_RECORDING) {
    shutdownAudioForIdle();
    listenRetryAt = millis() + 1000;
    return;
  }
  recordingCommand = true;
  commandStarted = millis();
  commandLastVoice = 0;
  candidateVoiceMs = 0;
  setStatusMessage("Capri escucha. Habla ahora", RGB565_RED);
}

void finishUtterance() {
  candidate.count -= trailingSilence;
  if (!segmentTooLong && candidate.count >= MinFrames) {
    if (enrolling) enrolUtterance();
    else if (matchesProfile()) startVoiceCommand();
  }
  resetSegment();
}

void collectFrame(int channel, int stride, float rms) {
  if (warmFrames > 0) {
    noiseFloor = 0.87f * noiseFloor + 0.13f * rms;
    --warmFrames;
    if (warmFrames == 0 && enrolling) trainingPrompt();
    return;
  }
  const bool voiced = rms > fmaxf(85.0f, noiseFloor * 2.8f);
  if (!voiced && candidate.count == 0) {
    noiseFloor = 0.98f * noiseFloor + 0.02f * rms;
    return;
  }
  trailingSilence = voiced ? 0 : trailingSilence + 1;
  if (candidate.count < MaxFrames) {
    candidate.frames[candidate.count++] = features(channel, stride);
  } else {
    segmentTooLong = true;
  }
  if (trailingSilence >= EndSilenceFrames) finishUtterance();
}
}  // namespace

void loadCapriProfile() {
  Preferences store;
  if (!store.begin("capri-wake", true)) return;
  enrolled = store.getBytesLength("profile") == sizeof(profile) &&
             store.getBytes("profile", &profile, sizeof(profile)) == sizeof(profile) &&
             profile.version == ProfileVersion;
  for (const auto& sample : profile.samples) {
    if (sample.count < MinFrames || sample.count > MaxFrames) enrolled = false;
  }
  armed = enrolled && store.getBool("enabled", false);
  store.end();
}

const char* capriSettingState() {
  if (enrolling) return "Aprendiendo";
  if (!enrolled) return "Sin entrenar";
  return armed ? "Activada" : "Desactivada";
}

void pauseCapriListening() {
  if (ownsMic && appState == STATE_IDLE) shutdownAudioForIdle();
  ownsMic = false;
  resetSegment();
}

void toggleCapriListening(bool retrain) {
  if (enrolling) {
    enrolling = false;
    pauseCapriListening();
    setStatusMessage("Aprendizaje cancelado", RGB565_YELLOW);
    return;
  }
  if (!enrolled || retrain) {
    pauseCapriListening();
    trainingCount = 0;
    enrollmentStarted = millis();
    enrolling = true;
    setStatusMessage("Preparando microfono Capri", uiColorAccentBlue());
    return;
  }
  armed = !armed;
  saveEnabled();
  if (!armed) pauseCapriListening();
  setStatusMessage(armed ? "Oye Capri activado" : "Escucha Capri pausada", uiColorAccentBlue());
}

void serviceCapriListening() {
  if (!armed && !enrolling) return;
  if (enrolling && (uiMode != UI_MODE_SETTINGS || screenLocked)) {
    enrolling = false;
    pauseCapriListening();
  }
  if (!armed && !enrolling) return;
  if (enrolling && millis() - enrollmentStarted >= EnrollmentTimeoutMs) {
    enrolling = false;
    pauseCapriListening();
    setStatusMessage("Tiempo agotado. Reintenta.", RGB565_YELLOW);
    return;
  }
  const bool listeningScreen = uiMode == UI_MODE_HOME || uiMode == UI_MODE_CHAT ||
                               (uiMode == UI_MODE_SETTINGS && enrolling);
  if (appState != STATE_IDLE || uploadTaskRunning || reminderOverlay.visible ||
      !listeningScreen || watchMemoryOpen()) {
    if (ownsMic) pauseCapriListening();
    return;
  }
  if (ownsMic && !audioReady) pauseCapriListening();
  if (!ownsMic) {
    if (listenRetryAt && int32_t(millis() - listenRetryAt) < 0) return;
    if (!initAudioHardware()) {
      listenRetryAt = millis() + 5000;
      if (enrolling) {
        enrolling = false;
        setStatusMessage("Capri: microfono no disponible", RGB565_RED);
      }
      return;
    }
    ownsMic = true;
    warmFrames = 20;
    noiseFloor = 45;
    prepareTables();
    return;
  }

  const int channels = audioChannelCount;
  if (channels < 1 || channels > 2) return;
  const size_t frameBytes = FrameSamples * channels * sizeof(int16_t);
  if (i2s.readBytes(reinterpret_cast<char*>(input), frameBytes) != frameBytes) return;
  const float left = energy(input, FrameSamples, channels);
  const float right = channels > 1 ? energy(input + 1, FrameSamples, channels) : 0;
  collectFrame(right > left ? 1 : 0, channels, fmaxf(left, right));
}

void updateCapriCommand(const uint8_t* pcm, size_t bytes) {
  if (!recordingCommand || audioChannelCount == 0) return;
  const int count = bytes / (sizeof(int16_t) * audioChannelCount);
  if (count == 0 || count > FrameSamples) return;
  memcpy(input, pcm, count * audioChannelCount * sizeof(int16_t));
  float rms = energy(input, count, audioChannelCount);
  if (audioChannelCount == 2) rms = fmaxf(rms, energy(input + 1, count, 2));
  if (rms > fmaxf(85.0f, commandNoiseFloor * 2.8f)) {
    candidateVoiceMs += (1000UL * count) / AUDIO_SAMPLE_RATE;
    commandLastVoice = millis();
  }
}

void resetCapriCommand() {
  recordingCommand = false;
}

void serviceCapriCommand() {
  if (!recordingCommand) return;
  if (appState != STATE_RECORDING) {
    recordingCommand = false;
    return;
  }
  const uint32_t now = millis();
  const uint32_t elapsed = now - commandStarted;
  const bool enoughVoice = candidateVoiceMs >= 120;
  if (enoughVoice && ((commandLastVoice && now - commandLastVoice >= CommandSilenceMs) ||
                      elapsed >= CommandMaxMs)) {
    recordingCommand = false;
    stopRecordingAndUpload();
  } else if ((!enoughVoice && elapsed >= CommandWaitMs) || elapsed >= CommandMaxMs) {
    recordingCommand = false;
    cancelRecordingAndDiscard();
    setStatusMessage("Capri no oyo un comando", RGB565_YELLOW);
  }
}
