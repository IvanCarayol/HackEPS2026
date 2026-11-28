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

struct SavedProfile {
  uint32_t revision;
  Profile data;
  uint8_t enabled;
  uint32_t checksum;
};

constexpr const char* ProfileFiles[] = {"/capri-a.bin", "/capri-b.bin"};
struct MenuCommand {
  LocalVoiceMenu menu;
  const char* phrase;
  const char* files[2];
};
constexpr MenuCommand MenuCommands[] = {
  {LocalVoiceMenu::Wifi, "Abrir wifi", {"/cmd-wifi-a.bin", "/cmd-wifi-b.bin"}},
  {LocalVoiceMenu::Chat, "Abrir chat", {"/cmd-chat-a.bin", "/cmd-chat-b.bin"}},
  {LocalVoiceMenu::Calendar, "Abrir calendario", {"/cmd-cal-a.bin", "/cmd-cal-b.bin"}},
  {LocalVoiceMenu::Orders, "Abrir pedidos", {"/cmd-order-a.bin", "/cmd-order-b.bin"}},
  {LocalVoiceMenu::Settings, "Abrir ajustes", {"/cmd-settings-a.bin", "/cmd-settings-b.bin"}},
  {LocalVoiceMenu::KilosChart, "Grafico de kilos", {"/cmd-kilos-a.bin", "/cmd-kilos-b.bin"}},
  {LocalVoiceMenu::CostChart, "Grafico de costes", {"/cmd-cost-a.bin", "/cmd-cost-b.bin"}},
};
constexpr int MenuCommandCount = sizeof(MenuCommands) / sizeof(MenuCommands[0]);
struct StorageSlot {
  int slot = -1;
  uint32_t revision = 0;
};
StorageSlot wakeStorage;
StorageSlot menuStorage[MenuCommandCount];
float menuVariation[MenuCommandCount];
int trainingMenu = -1;
bool trainingOneMenu = false;

int nextUntrainedMenu(int start) {
  while (start < MenuCommandCount && menuStorage[start].slot >= 0) ++start;
  return start;
}
SavedProfile diskProfile;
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
float variation = 0;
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

bool validProfile(const Profile& data) {
  if (data.version != ProfileVersion) return false;
  for (const auto& sample : data.samples) {
    if (sample.count < MinFrames || sample.count > MaxFrames) return false;
  }
  return true;
}

uint32_t profileChecksum(const SavedProfile& saved) {
  uint32_t checksum = (2166136261U ^ saved.revision) * 16777619U;
  const auto* bytes = reinterpret_cast<const uint8_t*>(&saved.data);
  for (size_t i = 0; i < sizeof(saved.data); ++i) checksum = (checksum ^ bytes[i]) * 16777619U;
  return (checksum ^ saved.enabled) * 16777619U;
}

bool readProfileSlot(const char* path) {
  File file = SD_MMC.open(path, FILE_READ);
  if (!file) return false;
  const bool complete = file.size() == sizeof(diskProfile) &&
                        file.read(reinterpret_cast<uint8_t*>(&diskProfile), sizeof(diskProfile)) == sizeof(diskProfile);
  file.close();
  return complete && diskProfile.revision > 0 && diskProfile.enabled <= 1 &&
         validProfile(diskProfile.data) && diskProfile.checksum == profileChecksum(diskProfile);
}

bool saveProfile(const Profile& data, bool enabled, int menu = -1) {
  if (!initSdCard()) return false;
  auto& storage = menu < 0 ? wakeStorage : menuStorage[menu];
  const int next = storage.slot == 0 ? 1 : 0;
  const uint32_t revision = storage.revision + 1;
  const char* path = menu < 0 ? ProfileFiles[next] : MenuCommands[menu].files[next];
  diskProfile.revision = revision;
  diskProfile.data = data;
  diskProfile.enabled = enabled;
  diskProfile.checksum = profileChecksum(diskProfile);
  File file = SD_MMC.open(path, FILE_WRITE);
  if (!file) return false;
  const size_t written = file.write(reinterpret_cast<const uint8_t*>(&diskProfile), sizeof(diskProfile));
  file.flush();
  file.close();
  if (written != sizeof(diskProfile) || !readProfileSlot(path) || diskProfile.revision != revision) return false;
  storage.slot = next;
  storage.revision = revision;
  if (menu < 0) USBSerial.printf("Capri: perfil guardado en SD (revision %lu)\n", static_cast<unsigned long>(revision));
  else USBSerial.printf("Capri: comando local guardado: %s\n", MenuCommands[menu].phrase);
  return true;
}

float profileVariation(const Profile& data) {
  const float a = distance(data.samples[0], data.samples[1]);
  const float b = distance(data.samples[0], data.samples[2]);
  const float c = distance(data.samples[1], data.samples[2]);
  return fmaxf(fminf(a, b), fminf(fmaxf(a, b), c));
}

void trainingPrompt() {
  markUserInteraction();
  const char* phrase = trainingMenu < 0 ? "Oye Capri" : MenuCommands[trainingMenu].phrase;
  setStatusMessage("Di " + String(phrase) + " (" + String(trainingCount + 1) + "/3)", uiColorAccentPurple());
}

void enrolUtterance() {
  if (trainingCount > 0 && distance(candidate, training.samples[0]) > 15.0f) {
    setStatusMessage("Repite la misma frase (" + String(trainingCount + 1) + "/3)", RGB565_YELLOW);
    return;
  }
  training.samples[trainingCount++] = candidate;
  USBSerial.printf("Capri: muestra %d/%d (%u cuadros)\n", trainingCount, TemplateCount, unsigned(candidate.count));
  enrollmentStarted = millis();
  if (trainingCount < TemplateCount) {
    trainingPrompt();
    return;
  }

  training.version = ProfileVersion;
  if (trainingMenu >= 0) {
    if (!saveProfile(training, true, trainingMenu)) {
      enrolling = false;
      setStatusMessage("Capri: revisa la tarjeta SD", RGB565_RED);
      return;
    }
    menuVariation[trainingMenu] = profileVariation(training);
    trainingMenu = trainingOneMenu ? MenuCommandCount : nextUntrainedMenu(trainingMenu + 1);
    if (trainingMenu < MenuCommandCount) {
      trainingCount = 0;
      trainingPrompt();
      return;
    }
    trainingMenu = -1;
    enrolling = false;
    setStatusMessage(trainingOneMenu ? "Comando guardado" : "Comandos locales listos", uiColorAccentPurple());
    return;
  }
  enrolling = false;
  if (!saveProfile(training, true)) {
    USBSerial.println("Capri: error escribiendo o verificando perfil en SD");
    setStatusMessage("Capri: revisa la tarjeta SD", RGB565_RED);
    return;
  }
  profile = training;
  variation = profileVariation(profile);
  enrolled = true;
  armed = true;
  setStatusMessage("Oye Capri activado", uiColorAccentPurple());
}

void nearestSamples(const Profile& data, float& best, float& second) {
  best = second = 10000;
  for (const auto& sample : data.samples) {
    const float score = distance(candidate, sample);
    if (score < best) {
      second = best;
      best = score;
    } else if (score < second) {
      second = score;
    }
  }
}

bool matchesProfile() {
  float best, second;
  nearestSamples(profile, best, second);
  const float bestLimit = fminf(10.5f, fmaxf(BestMatchThreshold, variation + 2.0f));
  const float secondLimit = fminf(12.0f, fmaxf(SecondMatchThreshold, variation + 3.0f));
  const bool detected = best <= bestLimit && second <= secondLimit;
  USBSerial.printf("Capri DTW: %.1f / %.1f, limites %.1f / %.1f, %u cuadros: %s\n",
                   best, second, bestLimit, secondLimit, unsigned(candidate.count),
                   detected ? "ACTIVACION" : "descartada");
  return detected;
}

void startVoiceCommand() {
  ownsMic = false;  // Transfer the existing microphone session to the recorder.
  commandNoiseFloor = noiseFloor;
  closeWatchMemory();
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
  if (initSdCard()) {
    for (int slot = 0; slot < 2; ++slot) {
      if (readProfileSlot(ProfileFiles[slot]) && diskProfile.revision > wakeStorage.revision) {
        wakeStorage.slot = slot;
        wakeStorage.revision = diskProfile.revision;
        profile = diskProfile.data;
        armed = diskProfile.enabled;
      }
    }
    for (int menu = 0; menu < MenuCommandCount; ++menu) {
      auto& storage = menuStorage[menu];
      for (int slot = 0; slot < 2; ++slot) {
        if (readProfileSlot(MenuCommands[menu].files[slot]) && diskProfile.revision > storage.revision) {
          storage.slot = slot;
          storage.revision = diskProfile.revision;
          menuVariation[menu] = profileVariation(diskProfile.data);
        }
      }
      USBSerial.printf("Capri: %s - %s\n", MenuCommands[menu].phrase,
                       storage.slot >= 0 ? "perfil cargado desde SD" : "sin perfil valido");
    }
  }
  if (wakeStorage.slot >= 0) {
    enrolled = true;
    variation = profileVariation(profile);
    USBSerial.println("Capri: perfil cargado desde SD");
    return;
  }
  Preferences store;
  if (!store.begin("capri-wake", true)) return;
  enrolled = store.getBytesLength("profile") == sizeof(profile) &&
             store.getBytes("profile", &profile, sizeof(profile)) == sizeof(profile) &&
             validProfile(profile);
  armed = enrolled && store.getBool("enabled", false);
  store.end();
  if (enrolled) {
    variation = profileVariation(profile);
    saveProfile(profile, armed);
  }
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
    trainingMenu = -1;
    enrollmentStarted = millis();
    enrolling = true;
    setStatusMessage("Preparando microfono Capri", uiColorAccentPurple());
    return;
  }
  armed = !armed;
  if (!saveProfile(profile, armed)) {
    USBSerial.println("Capri: ajuste activo en esta sesion, SD no disponible");
    if (!armed) pauseCapriListening();
    setStatusMessage("Ajuste temporal. Revisa SD.", RGB565_YELLOW);
    return;
  }
  if (!armed) pauseCapriListening();
  setStatusMessage(armed ? "Oye Capri activado" : "Escucha Capri pausada", uiColorAccentPurple());
}

int localVoiceMenuCount() {
  return MenuCommandCount;
}

const char* localVoiceMenuName(int menu) {
  return MenuCommands[menu].phrase;
}

bool localVoiceMenuTrained(int menu) {
  return menuStorage[menu].slot >= 0;
}

void cancelLocalVoiceTraining() {
  if (!enrolling || trainingMenu < 0) return;
  enrolling = false;
  trainingMenu = -1;
  pauseCapriListening();
}

void trainLocalVoiceMenus(int menu) {
  if (enrolling) {
    toggleCapriListening(false);
    return;
  }
  if (menu >= MenuCommandCount) return;
  const int next = menu < 0 ? nextUntrainedMenu(0) : menu;
  if (next == MenuCommandCount) {
    setStatusMessage("Todos los comandos entrenados", uiColorAccentPurple());
    return;
  }
  pauseCapriListening();
  trainingOneMenu = menu >= 0;
  trainingMenu = next;
  trainingCount = 0;
  enrollmentStarted = millis();
  enrolling = true;
  setStatusMessage("Preparando microfono Capri", uiColorAccentPurple());
}

LocalVoiceMenu recognizeLocalVoiceMenu(bool& repeat) {
  repeat = false;
  if (audioChannelCount < 1 || audioChannelCount > 2) return LocalVoiceMenu::None;
  bool trained = false;
  for (const auto& storage : menuStorage) trained |= storage.slot >= 0;
  if (!trained) return LocalVoiceMenu::None;

  File file = SD_MMC.open(RECORDING_FILE_PATH, FILE_READ);
  if (!file || !file.seek(WAV_HEADER_SIZE)) return LocalVoiceMenu::None;
  prepareTables();
  resetSegment();
  const size_t bytes = FrameSamples * audioChannelCount * sizeof(int16_t);
  float baseline = 45;
  int voicedEnd = 0;
  int voicedFrames = 0;
  int quietFrames = 0;
  bool consumedWake = false;
  constexpr int PhraseGapFrames = 27;  // About 430 ms at 16 kHz.
  constexpr int MinVoicedFrames = 8;
  while (file.read(reinterpret_cast<uint8_t*>(input), bytes) == bytes) {
    const float left = energy(input, FrameSamples, audioChannelCount);
    const float right = audioChannelCount == 2 ? energy(input + 1, FrameSamples, 2) : 0;
    const float rms = fmaxf(left, right);
    const bool voiced = rms > fmaxf(85.0f, baseline * 2.8f);
    if (!voiced && (candidate.count == 0 || quietFrames >= PhraseGapFrames)) {
      baseline = 0.98f * baseline + 0.02f * rms;
      continue;
    }
    if (voiced && quietFrames >= PhraseGapFrames) {
      candidate.count = voicedEnd;
      if (voicedFrames >= MinVoicedFrames) {
        if (consumedWake || !enrolled || !matchesProfile()) {
          segmentTooLong = true;
          break;
        }
        consumedWake = true;
        USBSerial.println("Capri local: prefijo Oye Capri omitido");
      }
      candidate.count = 0;
      voicedEnd = 0;
      voicedFrames = 0;
    }
    quietFrames = voiced ? 0 : quietFrames + 1;
    if (candidate.count < MaxFrames) {
      candidate.frames[candidate.count++] = features(right > left ? 1 : 0, audioChannelCount);
      if (voiced) {
        voicedEnd = candidate.count;
        ++voicedFrames;
      }
    } else if (voiced) {
      segmentTooLong = true;
      break;
    }
  }
  file.close();
  candidate.count = voicedEnd;
  const int evaluatedFrames = candidate.count;
  int winner = -1;
  float lowest = 10000, runnerUp = lowest;
  bool closeMatch = false;
  if (!segmentTooLong && voicedFrames >= MinVoicedFrames && candidate.count >= MinFrames) {
    for (int menu = 0; menu < MenuCommandCount; ++menu) {
      const int slot = menuStorage[menu].slot;
      if (slot < 0 || !readProfileSlot(MenuCommands[menu].files[slot])) continue;
      float best, second;
      nearestSamples(diskProfile.data, best, second);
      const float spread = menuVariation[menu];
      const float limit = fminf(8.7f, fmaxf(5.5f, spread + 1.8f));
      const float secondLimit = fminf(10.0f, fmaxf(7.0f, spread + 2.8f));
      USBSerial.printf("Capri local: %s %.1f/%.1f (limites %.1f/%.1f)\n",
                       MenuCommands[menu].phrase, best, second, limit, secondLimit);
      if (best > limit || second > secondLimit) {
        closeMatch |= best <= limit + 0.7f && second <= secondLimit + 1.0f;
        continue;
      }
      const float score = (best + second) / 2;
      if (score < lowest) {
        runnerUp = lowest;
        lowest = score;
        winner = menu;
      } else if (score < runnerUp) {
        runnerUp = score;
      }
    }
  }
  const bool invalidSegment = segmentTooLong;
  const bool wakeOnly = !invalidSegment && winner < 0 && !closeMatch &&
                        !consumedWake && enrolled && matchesProfile();
  resetSegment();
  if (winner < 0 || runnerUp - lowest < 1.5f) {
    repeat = !invalidSegment && (winner >= 0 || closeMatch || wakeOnly);
    USBSerial.printf("Capri local: %s (%d cuadros)%s\n",
                     repeat ? "repetir comando" : "sin coincidencia", evaluatedFrames,
                     invalidSegment ? ", varias frases o segmento largo" : "");
    return LocalVoiceMenu::None;
  }
  USBSerial.printf("Capri: comando local: %s (%.1f)\n", MenuCommands[winner].phrase, lowest);
  return MenuCommands[winner].menu;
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
  if (appState != STATE_IDLE || uploadTaskRunning || reminderOverlay.visible) {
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
    USBSerial.println("Capri: fin de captura del comando");
    stopRecordingAndUpload();
  } else if ((!enoughVoice && elapsed >= CommandWaitMs) || elapsed >= CommandMaxMs) {
    recordingCommand = false;
    cancelRecordingAndDiscard();
    setStatusMessage("Capri no oyo un comando", RGB565_YELLOW);
  }
}
