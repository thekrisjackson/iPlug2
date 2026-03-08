// VST3_ModuleStubs.cpp
// Algunas configuraciones antiguas/link estático pueden no enlazar
// las definiciones de InitModule/DeinitModule del SDK. Proveemos stubs.

extern "C" bool InitModule()    { return true; }
extern "C" bool DeinitModule()  { return true; }
