// ===== Mic Rack DSP - Channel Strip Vocal Completo =====
// Este archivo contiene todas las estructuras DSP necesarias para el channel strip vocal

#pragma once

#include <cmath>
#include <algorithm>
#include <atomic>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// ===== Biquad RBJ =====
struct Biquad
{
  double b0=1, b1=0, b2=0, a1=0, a2=0;
  double z1L=0, z2L=0, z1R=0, z2R=0;

  inline void reset() { z1L=z2L=z1R=z2R=0; }

  inline void setHighPass(double fs, double fc, double Q)
  {
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/(2.0*Q), a0 = 1.0 + alpha;
    b0 =  (1.0 + c)*0.5 / a0;  b1 = -(1.0 + c)     / a0;  b2 =  (1.0 + c)*0.5 / a0;
    a1 =  -2.0*c       / a0;   a2 =  (1.0 - alpha) / a0;
  }
  
  inline void setLowPass(double fs, double fc, double Q)
  {
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/(2.0*Q), a0 = 1.0 + alpha;
    b0 = (1.0 - c)*0.5 / a0;   b1 =  (1.0 - c)     / a0;  b2 = (1.0 - c)*0.5 / a0;
    a1 = -2.0*c       / a0;    a2 =  (1.0 - alpha) / a0;
  }
  
  inline void setPeak(double fs, double fc, double Q, double gDB)
  {
    const double A = std::pow(10.0, gDB/40.0);
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/(2.0*Q), a0 = 1.0 + alpha/A;
    b0 = (1.0 + alpha*A) / a0; b1 = (-2.0*c)       / a0;  b2 = (1.0 - alpha*A) / a0;
    a1 = (-2.0*c)        / a0; a2 = (1.0 - alpha/A) / a0;
  }
  
  inline void setLowShelf(double fs, double fc, double slope, double gDB)
  {
    const double A = std::pow(10.0, gDB/40.0);
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/2.0 * std::sqrt((A+1.0/A)*(1.0/slope-1.0)+2.0);
    const double a0 = (A+1) + (A-1)*c + 2*std::sqrt(A)*alpha;
    b0 =  A*((A+1) - (A-1)*c + 2*std::sqrt(A)*alpha) / a0;
    b1 =  2*A*((A-1) - (A+1)*c)                       / a0;
    b2 =  A*((A+1) - (A-1)*c - 2*std::sqrt(A)*alpha) / a0;
    a1 = -2*((A-1) + (A+1)*c)                         / a0;
    a2 =  ((A+1) + (A-1)*c - 2*std::sqrt(A)*alpha)    / a0;
  }
  
  inline void setHighShelf(double fs, double fc, double slope, double gDB)
  {
    const double A = std::pow(10.0, gDB/40.0);
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/2.0 * std::sqrt((A+1.0/A)*(1.0/slope-1.0)+2.0);
    const double a0 = (A+1) - (A-1)*c + 2*std::sqrt(A)*alpha;
    b0 =  A*((A+1) + (A-1)*c + 2*std::sqrt(A)*alpha) / a0;
    b1 = -2*A*((A-1) + (A+1)*c)                      / a0;
    b2 =  A*((A+1) + (A-1)*c - 2*std::sqrt(A)*alpha) / a0;
    a1 =  2*((A-1) - (A+1)*c)                        / a0;
    a2 =  ((A+1) - (A-1)*c - 2*std::sqrt(A)*alpha)   / a0;
  }
  
  inline void setBandPass(double fs, double fc, double Q)
  {
    const double w0 = 2.0*M_PI*fc/fs, c = std::cos(w0), s = std::sin(w0);
    const double alpha = s/(2.0*Q), a0 = 1.0 + alpha;
    b0 = alpha / a0;  b1 = 0.0;  b2 = -alpha / a0;
    a1 = -2.0*c / a0;  a2 = (1.0 - alpha) / a0;
  }

  inline float processL(float x){ const double y=b0*x+z1L; z1L=b1*x+z2L-a1*y; z2L=b2*x-a2*y; return (float)y; }
  inline float processR(float x){ const double y=b0*x+z1R; z1R=b1*x+z2R-a1*y; z2R=b2*x-a2*y; return (float)y; }
};

// ===== HPF de entrada (rumble/handling) =====
struct InputHPF
{
  Biquad filter;
  double lastSR = 0.0;
  double lastFreq = 0.0;
  
  inline void reset() { filter.reset(); }
  
  inline void update(double fs, double fc)
  {
    if (fs == lastSR && fc == lastFreq) return;
    lastSR = fs; lastFreq = fc;
    filter.setHighPass(fs, fc, 0.707);
  }
  
  inline void process(float& L, float& R)
  {
    L = filter.processL(L);
    R = filter.processR(R);
  }
};

// ===== Preamp/Voicing (saturación armónica limpia + EQ compensado) =====
struct PreampVoicing
{
  float drive = 0.f;
  float makeup = 1.f;
  Biquad eqComp;  // EQ compensado para acercar timbre a mic premium
  double lastSR = 0.0;
  double lastDrive = 0.0;
  
  inline void reset() { eqComp.reset(); }
  
  inline void update(double fs, double driveDB)
  {
    if (fs == lastSR && driveDB == lastDrive) return;
    lastSR = fs; lastDrive = driveDB;
    drive = (float)std::pow(10.0, driveDB / 20.0);
    makeup = 1.0f / (1.0f + drive * 0.1f);  // Compensación automática
    
    // EQ compensado: ligero boost en presencia (3-5 kHz) y air (10-12 kHz)
    // para simular característica de mic premium
    eqComp.setPeak(fs, 4000.0, 1.5, 1.5);  // +1.5 dB @ 4 kHz
    eqComp.setHighShelf(fs, 11000.0, 1.0, 0.8);  // +0.8 dB @ 11 kHz
  }
  
  inline float saturate(float x)
  {
    // Saturación armónica limpia (tanh suavizado)
    const float xd = x * drive;
    const float saturated = std::tanh(xd * 0.8f) * 1.2f;  // Suave, musical
    return saturated * makeup;
  }
  
  inline void process(float& L, float& R)
  {
    // Saturación
    L = saturate(L);
    R = saturate(R);
    
    // EQ compensado
    L = eqComp.processL(L);
    R = eqComp.processR(R);
  }
};

// ===== De-esser (banda dinámica 5-9 kHz) =====
struct Deesser
{
  Biquad bandpass;
  float env = 0.f;
  float threshold = 0.f;
  float ratio = 0.f;
  float amount = 0.f;
  double lastSR = 0.0;
  double lastFreq = 0.0;
  double lastAmount = 0.0;
  
  inline void reset() { bandpass.reset(); env = 0.f; }
  
  inline void update(double fs, double freq, double amountPct, double thresholdDB, double ratioVal)
  {
    if (fs == lastSR && freq == lastFreq && amountPct == lastAmount) {
      threshold = (float)std::pow(10.0, thresholdDB / 20.0);
      ratio = (float)ratioVal;
      amount = (float)(amountPct / 100.0);
      return;
    }
    lastSR = fs; lastFreq = freq; lastAmount = amountPct;
    threshold = (float)std::pow(10.0, thresholdDB / 20.0);
    ratio = (float)ratioVal;
    amount = (float)(amountPct / 100.0);
    
    // Bandpass centrado en freq (5-9 kHz)
    bandpass.setBandPass(fs, freq, 2.0);  // Q = 2.0 (banda estrecha)
  }
  
  inline void process(float& L, float& R, float fs)
  {
    // Extraer banda problemática
    const float bandL = bandpass.processL(L);
    const float bandR = bandpass.processR(R);
    
    // Detector de envolvente (peak)
    const float atk = std::exp(-1.f/(0.001f*fs));  // 1 ms attack (muy rápido)
    const float rel = std::exp(-1.f/(0.010f*fs));  // 10 ms release (rápido)
    
    const float peakL = std::fabs(bandL);
    const float peakR = std::fabs(bandR);
    const float peak = std::max(peakL, peakR);
    
    // Compresión de banda
    float gain = 1.f;
    if (peak > threshold) {
      const float over = peak - threshold;
      const float compressed = threshold + over / ratio;
      gain = compressed / (peak + 1e-12f);
    }
    
    // Envolvente suavizada
    env = (gain < env) ? (atk*env + (1.f-atk)*gain) : (rel*env + (1.f-rel)*gain);
    
    // Aplicar reducción de sibilancia
    const float reduction = 1.f - (1.f - env) * amount;
    L *= (1.f - amount) + reduction * amount;  // Mezcla controlada
    R *= (1.f - amount) + reduction * amount;
  }
};

// ===== Compresor principal (VCA, program-dependent, estéreo linked) =====
struct MainCompressor
{
  float env = 1.f;  // Envolvente compartida entre canales (linked)
  float threshold = 0.f;
  float ratio = 0.f;
  float attack = 0.f;
  float release = 0.f;
  double lastSR = 0.0;
  
  inline void reset() { env = 1.f; }
  
  inline void update(double fs, double thresholdDB, double ratioVal, double attackMs, double releaseMs)
  {
    if (fs == lastSR) {
      threshold = (float)std::pow(10.0, thresholdDB / 20.0);
      ratio = (float)ratioVal;
      attack = (float)std::exp(-1.0 / (attackMs * 0.001 * fs));
      release = (float)std::exp(-1.0 / (releaseMs * 0.001 * fs));
      return;
    }
    lastSR = fs;
    threshold = (float)std::pow(10.0, thresholdDB / 20.0);
    ratio = (float)ratioVal;
    attack = (float)std::exp(-1.0 / (attackMs * 0.001 * fs));
    release = (float)std::exp(-1.0 / (releaseMs * 0.001 * fs));
  }
  
  inline void process(float& L, float& R, float fs)
  {
    // Detector RMS estéreo (usar el canal más fuerte para compresión linked)
    const float rmsL = std::sqrt(L*L + 1e-12f);
    const float rmsR = std::sqrt(R*R + 1e-12f);
    const float rms = std::max(rmsL, rmsR);  // Linked: usar el máximo
    
    // Compresión program-dependent (knee suave)
    float gain = 1.f;
    if (rms > threshold * 0.7f) {  // Knee suave
      const float over = rms - threshold;
      const float compressed = threshold + over / ratio;
      gain = compressed / (rms + 1e-12f);
      // Knee suave
      const float knee = std::max(0.f, std::min(1.f, (rms - threshold * 0.7f) / (threshold * 0.3f)));
      gain = gain * (1.f - knee * 0.3f) + 1.f * (knee * 0.3f);
    }
    
    // Envolvente suavizada (compartida entre canales)
    const float atk = attack;
    const float rel = release;
    env = (gain < env) ? (atk*env + (1.f-atk)*gain) : (rel*env + (1.f-rel)*gain);
    
    // Aplicar ganancia a ambos canales
    L *= env;
    R *= env;
  }
};

// ===== Compresión paralela mejorada (HPF sidechain, CompMix independiente) =====
struct ParallelCompressor
{
  Biquad sidechainHPF;
  float envL = 1.f, envR = 1.f;
  float threshold = 0.f;
  float ratio = 0.f;
  float mix = 0.f;
  double lastSR = 0.0;
  double lastHPF = 0.0;
  
  inline void reset() { sidechainHPF.reset(); envL = envR = 1.f; }
  
  inline void update(double fs, double hpfFreq, double thresholdDB, double ratioVal, double mixPct)
  {
    if (fs == lastSR && hpfFreq == lastHPF) {
      threshold = (float)std::pow(10.0, thresholdDB / 20.0);
      ratio = (float)ratioVal;
      mix = (float)(mixPct / 100.0);
      return;
    }
    lastSR = fs; lastHPF = hpfFreq;
    threshold = (float)std::pow(10.0, thresholdDB / 20.0);
    ratio = (float)ratioVal;
    mix = (float)(mixPct / 100.0);
    
    // HPF en sidechain (evita bombeo con graves)
    sidechainHPF.setHighPass(fs, hpfFreq, 0.707);
  }
  
  inline void process(float& L, float& R, float fs)
  {
    // Sidechain: extraer frecuencias medias/altas
    const float sideL = sidechainHPF.processL(L);
    const float sideR = sidechainHPF.processR(R);
    
    // Detector peak
    const float atk = std::exp(-1.f/(0.002f*fs));  // 2 ms attack
    const float rel = std::exp(-1.f/(0.080f*fs));  // 80 ms release
    
    const float peakL = std::fabs(sideL);
    const float peakR = std::fabs(sideR);
    
    // Compresión
    float gL = 1.f;
    if (peakL > threshold) {
      const float over = peakL - threshold;
      const float compressed = threshold + over / ratio;
      gL = compressed / (peakL + 1e-12f);
      gL = std::pow(gL, 0.7f);  // Curva suave
    }
    
    float gR = 1.f;
    if (peakR > threshold) {
      const float over = peakR - threshold;
      const float compressed = threshold + over / ratio;
      gR = compressed / (peakR + 1e-12f);
      gR = std::pow(gR, 0.7f);
    }
    
    // Envolvente
    envL = (gL < envL) ? (atk*envL + (1.f-atk)*gL) : (rel*envL + (1.f-rel)*gL);
    envR = (gR < envR) ? (atk*envR + (1.f-atk)*gR) : (rel*envR + (1.f-rel)*gR);
    
    // Mezclar señal comprimida
    const float compL = L * envL;
    const float compR = R * envR;
    L = L * (1.f - mix) + compL * mix;
    R = R * (1.f - mix) + compR * mix;
  }
};

// ===== WARM (tilt + leve armónico bajo) =====
struct WarmFilter
{
  Biquad tilt;
  float amount = 0.f;
  double lastSR = 0.0;
  double lastAmount = 0.0;
  
  inline void reset() { tilt.reset(); }
  
  inline void update(double fs, double amountDB)
  {
    if (fs == lastSR && amountDB == lastAmount) return;
    lastSR = fs; lastAmount = amountDB;
    amount = (float)amountDB;
    
    // Tilt filter (pivote ~650 Hz): boost graves, cut agudos o viceversa
    if (amount > 0.f) {
      // Boost graves, cut agudos
      tilt.setLowShelf(fs, 650.0, 1.0, amount);
      tilt.setHighShelf(fs, 650.0, 1.0, -amount * 0.7f);
    } else {
      // Cut graves, boost agudos
      tilt.setLowShelf(fs, 650.0, 1.0, amount);
      tilt.setHighShelf(fs, 650.0, 1.0, -amount * 0.7f);
    }
  }
  
  inline void process(float& L, float& R)
  {
    if (std::fabs(amount) < 0.1f) return;  // Bypass si amount es muy pequeño
    L = tilt.processL(L);
    R = tilt.processR(R);
  }
};

// ===== AIR (shelf alto musical, resistente a sibilancia) =====
struct AirFilter
{
  Biquad shelf;
  float amount = 0.f;
  double lastSR = 0.0;
  double lastAmount = 0.0;
  
  inline void reset() { shelf.reset(); }
  
  inline void update(double fs, double amountDB)
  {
    if (fs == lastSR && amountDB == lastAmount) return;
    lastSR = fs; lastAmount = amountDB;
    amount = (float)amountDB;
    
    // High shelf @ 12 kHz (musical, evita sibilancia)
    shelf.setHighShelf(fs, 12000.0, 1.2, amount);
  }
  
  inline void process(float& L, float& R)
  {
    if (std::fabs(amount) < 0.1f) return;
    L = shelf.processL(L);
    R = shelf.processR(R);
  }
};

// ===== NOISE (HPF + LPF para reducción de ruido de fondo) =====
struct NoiseFilter
{
  Biquad hpf;
  Biquad lpf;
  bool enabled = false;
  double lastSR = 0.0;
  double lastHPF = 0.0;
  double lastLPF = 0.0;
  
  inline void reset() { hpf.reset(); lpf.reset(); }
  
  inline void update(double fs, double hpfFreq, double lpfFreq, bool on)
  {
    if (fs == lastSR && hpfFreq == lastHPF && lpfFreq == lastLPF && enabled == on) return;
    lastSR = fs; lastHPF = hpfFreq; lastLPF = lpfFreq; enabled = on;
    
    if (enabled) {
      // HPF @ 120 Hz para eliminar rumble y ruido de bajo
      hpf.setHighPass(fs, hpfFreq, 0.707);
      // LPF @ 12 kHz para eliminar ruido de alta frecuencia
      lpf.setLowPass(fs, lpfFreq, 0.707);
    }
  }
  
  inline void process(float& L, float& R)
  {
    if (!enabled) return;
    L = hpf.processL(L);
    R = hpf.processR(R);
    L = lpf.processL(L);
    R = lpf.processR(R);
  }
};

// ===== Binaural/Panner tipo Orbit (ITD/ILD + Crossfeed) =====
struct BinauralPanner
{
  float width = 1.f;
  float azimuth = 0.f;
  float crossfeed = 0.f;
  float delayL = 0.f, delayR = 0.f;
  float gainL = 1.f, gainR = 1.f;
  static constexpr int kDelaySize = 4096;
  float delayBufferL[kDelaySize] = {0.f};
  float delayBufferR[kDelaySize] = {0.f};
  int writePos = 0;
  double lastSR = 0.0;
  
  inline void reset() {
    std::memset(delayBufferL, 0, sizeof(delayBufferL));
    std::memset(delayBufferR, 0, sizeof(delayBufferR));
    writePos = 0;
  }
  
  inline void update(double fs, double widthPct, double azimuthDeg, double crossfeedPct)
  {
    if (fs == lastSR) {
      width = (float)(widthPct / 100.0);
      azimuth = (float)(azimuthDeg * M_PI / 180.0);  // Convertir a radianes
      crossfeed = (float)(crossfeedPct / 100.0);
      
      // ITD (Interaural Time Difference): delay basado en azimuth
      // Máximo delay ~0.7 ms para sonido completamente lateral
      const float maxDelay = (float)(0.0007 * fs);  // 0.7 ms
      delayL = maxDelay * std::sin(std::max(0.f, azimuth));  // Delay izquierdo si azimuth > 0
      delayR = maxDelay * std::sin(std::max(0.f, -azimuth)); // Delay derecho si azimuth < 0
      
      // ILD (Interaural Level Difference): ganancia basada en azimuth y width
      const float pan = std::sin(azimuth) * width;
      gainL = std::sqrt((1.f - pan) * 0.5f);
      gainR = std::sqrt((1.f + pan) * 0.5f);
      return;
    }
    lastSR = fs;
    width = (float)(widthPct / 100.0);
    azimuth = (float)(azimuthDeg * M_PI / 180.0);
    crossfeed = (float)(crossfeedPct / 100.0);
    
    const float maxDelay = (float)(0.0007 * fs);
    delayL = maxDelay * std::sin(std::max(0.f, azimuth));
    delayR = maxDelay * std::sin(std::max(0.f, -azimuth));
    
    const float pan = std::sin(azimuth) * width;
    gainL = std::sqrt((1.f - pan) * 0.5f);
    gainR = std::sqrt((1.f + pan) * 0.5f);
  }
  
  inline void process(float& L, float& R, float fs)
  {
    // Si no hay width ni crossfeed, bypass el procesamiento para evitar efectos no deseados
    if (width <= 0.01f && crossfeed <= 0.01f && std::fabs(azimuth) < 0.01f) {
      return; // Bypass completo si no hay efecto activo
    }
    
    // Aplicar delay (ITD) - solo si hay azimuth significativo
    const int delaySamplesL = (int)delayL;
    const int delaySamplesR = (int)delayR;
    
    float delayedL = L;
    float delayedR = R;
    
    // Solo aplicar delay si es significativo (> 1 muestra)
    if (delaySamplesL > 1 || delaySamplesR > 1) {
      const int readPosL = (writePos - delaySamplesL + kDelaySize) % kDelaySize;
      const int readPosR = (writePos - delaySamplesR + kDelaySize) % kDelaySize;
      
      delayedL = delayBufferL[readPosL];
      delayedR = delayBufferR[readPosR];
      
      // Escribir en buffer de delay
      delayBufferL[writePos] = L;
      delayBufferR[writePos] = R;
      writePos = (writePos + 1) % kDelaySize;
    } else {
      // Sin delay significativo, solo actualizar writePos para mantener sincronización
      delayBufferL[writePos] = L;
      delayBufferR[writePos] = R;
      writePos = (writePos + 1) % kDelaySize;
    }
    
    // Aplicar ganancia (ILD)
    L = delayedL * gainL;
    R = delayedR * gainR;
    
    // Crossfeed (mezcla cruzada para mayor naturalidad en auriculares)
    // Reducido para evitar efectos de reverb no deseados
    if (crossfeed > 0.f) {
      const float cf = crossfeed * 0.15f;  // Reducido de 0.3f a 0.15f para evitar resonancias
      const float mixedL = L + R * cf;
      const float mixedR = R + L * cf;
      L = mixedL;
      R = mixedR;
    }
  }
};

// ===== Soft-clip (saturación suave) =====
struct SoftClip
{
  inline float process(float x)
  {
    // Soft-clip suave (tanh)
    const float thresh = 0.8f;
    if (std::fabs(x) > thresh) {
      const float sign = (x > 0.f) ? 1.f : -1.f;
      const float over = std::fabs(x) - thresh;
      const float clipped = thresh + (1.f - thresh) * std::tanh(over / (1.f - thresh));
      return sign * clipped;
    }
    return x;
  }
};

// ===== Limiter mejorado =====
struct Limiter
{
  float envL = 1.f, envR = 1.f;
  float threshold = 0.f;
  bool enabled = true;
  
  inline void reset() { envL = envR = 1.f; }
  
  inline void update(double thresholdDB, bool on)
  {
    threshold = (float)std::pow(10.0, thresholdDB / 20.0);
    enabled = on;
  }
  
  inline void process(float& L, float& R, float fs)
  {
    if (!enabled) return;
    
    const float atk = std::exp(-1.f/(0.001f*fs));  // 1 ms attack
    const float rel = std::exp(-1.f/(0.050f*fs));  // 50 ms release
    
    const float aL = std::fabs(L);
    const float aR = std::fabs(R);
    const float gL = (aL > threshold) ? (threshold/(aL+1e-12f)) : 1.f;
    const float gR = (aR > threshold) ? (threshold/(aR+1e-12f)) : 1.f;
    
    envL = (gL < envL) ? (atk*envL + (1.f-atk)*gL) : (rel*envL + (1.f-rel)*gL);
    envR = (gR < envR) ? (atk*envR + (1.f-atk)*gR) : (rel*envR + (1.f-rel)*gR);
    
    L *= envL;
    R *= envR;
  }
};

// ===== Auto-gain mejorado =====
struct AutoGain
{
  float targetRMS = -16.f;
  float gainL = 1.f, gainR = 1.f;
  float rmsLevelL = -90.f, rmsLevelR = -90.f;
  float rmsAccumL = 0.f, rmsAccumR = 0.f;
  int rmsCount = 0;
  bool enabled = true;
  
  inline void reset() {
    gainL = gainR = 1.f;
    rmsLevelL = rmsLevelR = -90.f;
    rmsAccumL = rmsAccumR = 0.f;
    rmsCount = 0;
  }
  
  inline void update(double targetDB, bool on)
  {
    targetRMS = (float)targetDB;
    enabled = on;
  }
  
  inline void process(float& L, float& R, float fs)
  {
    if (!enabled) return;
    
    const int windowSize = (int)(0.1f * fs);  // 100 ms
    rmsAccumL += L * L;
    rmsAccumR += R * R;
    rmsCount++;
    
    if (rmsCount >= windowSize) {
      const float rmsL = std::sqrt(rmsAccumL / (float)windowSize + 1e-12f);
      const float rmsR = std::sqrt(rmsAccumR / (float)windowSize + 1e-12f);
      
      const float rmsDBL = 20.f * std::log10(std::max(rmsL, 1e-6f));
      const float rmsDBR = 20.f * std::log10(std::max(rmsR, 1e-6f));
      
      const float smooth = 0.15f;
      rmsLevelL = smooth * rmsDBL + (1.f - smooth) * rmsLevelL;
      rmsLevelR = smooth * rmsDBR + (1.f - smooth) * rmsLevelR;
      
      rmsAccumL = rmsAccumR = 0.f;
      rmsCount = 0;
    }
    
    if (rmsLevelL > -80.f) {
      const float gainDBL = targetRMS - rmsLevelL;
      const float gainDBR = targetRMS - rmsLevelR;
      
      const float maxGainDB = 10.f;
      const float minGainDB = -8.f;
      
      const float gainDBClampedL = std::max(minGainDB, std::min(maxGainDB, gainDBL));
      const float gainDBClampedR = std::max(minGainDB, std::min(maxGainDB, gainDBR));
      
      const float targetGainL = std::pow(10.f, gainDBClampedL / 20.f);
      const float targetGainR = std::pow(10.f, gainDBClampedR / 20.f);
      
      const float gainSmooth = std::exp(-1.f/(0.030f*fs));
      gainL = gainSmooth * gainL + (1.f - gainSmooth) * targetGainL;
      gainR = gainSmooth * gainR + (1.f - gainSmooth) * targetGainR;
    }
    
    L *= gainL;
    R *= gainR;
  }
};

// ===== FOCUS Macro (controla múltiples parámetros) =====
struct FocusMacro
{
  // FOCUS controla:
  // - Ratio compresor principal
  // - Attack/Release compresor
  // - Drive preamp
  // - De-esser amount
  // - AIR/WARM amount
  // - CompMix paralelo
  
  inline void updateParams(double focusNorm, double& compRatio, double& compAttack, double& compRelease,
                          double& preampDrive, double& deesserAmount, double& warmAmount, 
                          double& airAmount, double& compMix)
  {
    // focusNorm: 0.0 (mínimo) a 1.0 (máximo)
    // Curva musical que aumenta compresión y presencia
    
    // Compresor: ratio 1:1 a 6:1, attack 50ms a 1ms, release 200ms a 50ms
    compRatio = 1.0 + focusNorm * 5.0;
    compAttack = 50.0 - focusNorm * 49.0;  // 50ms -> 1ms
    compRelease = 200.0 - focusNorm * 150.0;  // 200ms -> 50ms
    
    // Preamp: drive 0 a 8 dB
    preampDrive = focusNorm * 8.0;
    
    // De-esser: amount 0 a 70%
    deesserAmount = focusNorm * 70.0;
    
    // WARM: amount -1 a +2 dB
    warmAmount = -1.0 + focusNorm * 3.0;
    
    // AIR: amount 0 a 4 dB
    airAmount = focusNorm * 4.0;
    
    // CompMix: 0 a 40%
    compMix = focusNorm * 40.0;
  }
};

