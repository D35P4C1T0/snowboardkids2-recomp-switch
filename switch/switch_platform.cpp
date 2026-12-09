#include <switch.h>

extern "C" {
// Full title-takeover homebrew runs with the Application applet profile and full RAM.
u32 __nx_applet_type = AppletType_Application;
size_t __nx_heap_size = 0;

// devkitPro's static libSDL2.a pulls in SDL_egl.o through SWITCH_bootstrap even
// though the Switch port renders exclusively through NVK Vulkan and never creates
// an SDL window or EGL context. Stub the 21 EGL entry points here so we do not
// have to link devkitPro's older Mesa libEGL.a alongside NVK's libvulkan.a.
static constexpr int kEglNotInitialized = 0x3001;

unsigned int eglBindAPI(unsigned int) { return 0; }
unsigned int eglChooseConfig(void*, const int*, void**, int, int*) { return 0; }
void* eglCreateContext(void*, void*, void*, const int*) { return nullptr; }
void* eglCreatePbufferSurface(void*, void*, const int*) { return nullptr; }
void* eglCreateWindowSurface(void*, void*, void*, const int*) { return nullptr; }
unsigned int eglDestroyContext(void*, void*) { return 0; }
unsigned int eglDestroySurface(void*, void*) { return 0; }
unsigned int eglGetConfigAttrib(void*, void*, int, int*) { return 0; }
void* eglGetDisplay(void*) { return nullptr; }
int eglGetError(void) { return kEglNotInitialized; }
void* eglGetPlatformDisplay(unsigned int, void*, const intptr_t*) { return nullptr; }
void* eglGetProcAddress(const char*) { return nullptr; }
unsigned int eglInitialize(void*, int*, int*) { return 0; }
unsigned int eglMakeCurrent(void*, void*, void*, void*) { return 0; }
unsigned int eglQueryAPI(void) { return 0; }
const char* eglQueryString(void*, int) { return nullptr; }
unsigned int eglSwapBuffers(void*, void*) { return 0; }
unsigned int eglSwapInterval(void*, int) { return 0; }
unsigned int eglTerminate(void*) { return 0; }
unsigned int eglWaitGL(void) { return 0; }
unsigned int eglWaitNative(int) { return 0; }
}
