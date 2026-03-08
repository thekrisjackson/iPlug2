// ForceBackend.h  → se inyecta primero en TODAS las TUs
// Usar SKIA en modo CPU. NO usar OpenGL.
#ifdef IGRAPHICS_GL
  #undef IGRAPHICS_GL
#endif
#ifdef IGRAPHICS_GL2
  #undef IGRAPHICS_GL2
#endif
#ifdef IGRAPHICS_GL3
  #undef IGRAPHICS_GL3
#endif
#ifdef IGRAPHICS_NANOVG
  #undef IGRAPHICS_NANOVG
#endif
#ifdef IGRAPHICS_CPU
  #undef IGRAPHICS_CPU
#endif
#ifdef IGRAPHICS_SKIA
  #undef IGRAPHICS_SKIA
#endif

#define IGRAPHICS_GL      0
#define IGRAPHICS_GL2     0
#define IGRAPHICS_GL3     0
#define IGRAPHICS_NANOVG  0
#define IGRAPHICS_CPU     1
#define IGRAPHICS_SKIA    1
