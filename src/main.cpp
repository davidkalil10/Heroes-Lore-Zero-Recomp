// main.cpp — ponto de entrada do recomp nativo de Heroes Lore: Zero
#include "platform/platform.h"
#include "midp/midp.h"
#include "vm/vm.h"

#define HL_DEV_SCREENSHOTS 1

#if defined(__has_include)
  #if __has_include(<SDL2/SDL.h>)
    #include <SDL2/SDL.h>
  #else
    #include <SDL.h>
  #endif
#else
  #include <SDL.h>
#endif
#include <cstdio>
#include <cstdarg>
#include <string>
#ifndef _WIN32
#include <unistd.h>
#ifdef __APPLE__
#include <TargetConditionals.h>
#if !TARGET_OS_IPHONE
#include <mach-o/dyld.h>
#include <limits.h>
#endif
#endif
#endif

namespace hl {
static FILE* s_bootLog = nullptr;
void boot_log(const char* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  vprintf(fmt, args);
  va_end(args);
  if (s_bootLog) {
    va_start(args, fmt);
    vfprintf(s_bootLog, fmt, args);
    va_end(args);
    fflush(s_bootLog);
  }
}
extern Object* g_serialRunnable;
std::string describeThrowable(VM& vm, Object* ex);
} // namespace hl

using hl::boot_log;

#ifdef _WIN32
#include <windows.h>
static LONG WINAPI hlCrashFilter(EXCEPTION_POINTERS* ep) {
  boot_log("\n[CRASH FATAL NATIVO] Excecao de Sistema: 0x%08X no endereco %p\n",
           ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress);
  if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
    boot_log("  -> ACCESS VIOLATION tentando %s endereco %p\n",
             ep->ExceptionRecord->ExceptionInformation[0] == 1 ? "ESCREVER no" : "LER do",
             (void*)ep->ExceptionRecord->ExceptionInformation[1]);
  }
  return EXCEPTION_CONTINUE_SEARCH;
}
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
  SetUnhandledExceptionFilter(hlCrashFilter);
#endif
  setvbuf(stdout, nullptr, _IONBF, 0);
  setvbuf(stderr, nullptr, _IONBF, 0);
  using namespace hl;
  if (argc > 0 && argv && argv[0]) {
    Platform::setExecutablePath(argv[0]);
  }
#if defined(__APPLE__) && !TARGET_OS_IPHONE
  {
    char exeBuf[PATH_MAX];
    uint32_t exeSz = sizeof(exeBuf);
    if (_NSGetExecutablePath(exeBuf, &exeSz) == 0) {
      char resolved[PATH_MAX];
      if (realpath(exeBuf, resolved)) {
        Platform::setExecutablePath(resolved);
      } else {
        Platform::setExecutablePath(exeBuf);
      }
    }
  }
#endif

#ifdef __SWITCH__
  s_bootLog = fopen("sdmc:/heroes_lore_boot.log", "a");
  if (!s_bootLog) s_bootLog = fopen("sdmc:/switch/heroes_lore/boot.log", "a");
  if (!s_bootLog) s_bootLog = fopen("heroes_lore_boot.log", "a");
  if (s_bootLog) {
    dup2(fileno(s_bootLog), STDOUT_FILENO);
    dup2(fileno(s_bootLog), STDERR_FILENO);
  }
#else
  s_bootLog = fopen("heroes_lore_boot.log", "w");
#endif

  boot_log("==================================================\n");

  boot_log(" Heroes Lore: Zero — Native Recomp\n");
  boot_log(" C++17 + SDL2 Pixel-Perfect Native Port (240x320 / 16:9 Widescreen)\n");
  boot_log(" Port Nativo por David Kalil Braga (2026) (Windows, Linux, Android, Switch)\n");
  boot_log("==================================================\n");

  int maxFrames = -1;
  bool autoStart = false;
  std::string dataDir = "reference/extracted";
  for (int i = 1; i < argc; i++) {
    std::string arg = argv[i];
    if (arg == "--frames" && i + 1 < argc) {
      maxFrames = std::atoi(argv[++i]);
    } else if (arg == "--auto-start") {
      autoStart = true;
    } else if (arg.rfind("--", 0) != 0) {
      dataDir = arg;
    }
  }
  if (dataDir == "reference/extracted") {
#ifdef __ANDROID__
    dataDir = ""; // No Android APK, os assets ficam na raiz do AssetManager
#elif defined(__SWITCH__)
    dataDir = "reference/extracted"; // No Switch, readAsset resolve via romfs:/ ou relativo
#else
    const char* candidates[] = {
      "reference/extracted",
      "../reference/extracted",
      "../../reference/extracted",
      "assets",
      "../assets",
      "usr/share/heroes_lore/assets",
      "/usr/share/heroes_lore/assets"
    };
    bool foundDataDir = false;
#ifdef __APPLE__
    {
      char* basePath = SDL_GetBasePath();
      if (basePath) {
        std::string bp(basePath);
        SDL_free(basePath);
        std::string bundleAssets = bp + "assets";
        auto testBuf = Platform::readAsset(bundleAssets + "/META-INF/MANIFEST.MF");
        if (!testBuf.empty()) {
          dataDir = bundleAssets;
          foundDataDir = true;
        }
      }
    }
#endif
    if (!foundDataDir) {
      for (const char* c : candidates) {
        auto testBuf = Platform::readAsset(std::string(c) + "/META-INF/MANIFEST.MF");
        if (!testBuf.empty()) { dataDir = c; break; }
      }
    }
#endif
  }
  boot_log("[Init] Usando pasta de dados: %s\n", dataDir.c_str());
  if (maxFrames > 0) {
    boot_log("[Init] Modo de teste ativado: encerrar apos %d quadros\n", maxFrames);
  }

  // Inicializa janela e áudio SDL2
  boot_log("[Init] Inicializando plataforma SDL2...\n");
  if (!Platform::init(1)) {
    boot_log("[Init] ERRO FATAL: Falha ao inicializar plataforma SDL2.\n");
    if (s_bootLog) fclose(s_bootLog);
    return 1;
  }
  boot_log("[Init] Plataforma SDL2 inicializada!\n");

  VM vm;
  boot_log("[Init] Inicializando VM J2ME...\n");
  vm.init(dataDir);
  boot_log("[Init] VM J2ME inicializada!\n");

  // Inicializa contexto de thread para a thread principal
  ThreadCtx mainCtx;
  mainCtx.id = vm.nextTid++;
  tctx = &mainCtx;
  vm.threads.push_back(&mainCtx);
  vm.mainCtx = &mainCtx;
  vm.mainTid = (unsigned long)SDL_ThreadID();

  // Cria Graphics para a tela principal (240x320 ou 568x320)
  ClassInfo* cg = vm.mustClass("javax/microedition/lcdui/Graphics");
  g_screenGraphics = vm.alloc<GraphicsObj>(cg, K_GRAPHICS);
  g_screenGraphics->target = nullptr;
  g_screenGraphics->resetClip();
  vm.roots.push_back(g_screenGraphics);

  boot_log("[Init] Carregando MIDlet principal rpg/RPGHeroEx...\n");
  ClassInfo* midletClass = vm.mustClass("rpg/RPGHeroEx");
  Object* midlet = vm.newObject(midletClass);
  vm.roots.push_back(midlet);

  vm.gilLock();
  tctx = &mainCtx;
  try {
    Value args[1];
    args[0].o = midlet;
    Value ret[2];
    boot_log("[Init] Chamando construtor <init>()...\n");
    vm.invoke(vm.mustMethod(midletClass, "<init>:()V"), args, ret);
    boot_log("[Init] <init>() concluído com sucesso.\n");
    boot_log("[Init] Chamando startApp()...\n");
    vm.invoke(vm.mustMethod(midletClass, "startApp:()V"), args, ret);
    boot_log("[Init] startApp() finalizou com sucesso!\n");

    // Desativa vpad.png na tela para controle nativo via teclado e gamepad
    ClassInfo* cf = vm.findClass("f");
    if (cf) {
      for (auto& fld : cf->fields) {
        if (fld.name == "a" && fld.desc == "Ljavax/microedition/lcdui/Image;" && fld.isStatic) {
          if (fld.index >= 0 && fld.index < (int)cf->statics.size()) {
            cf->statics[fld.index].o = nullptr;
            boot_log("[Init] Touch Virtual Pad (vpad.png) desativado para renderizacao limpa.\n");
          }
        }
      }
    }

    // Sincroniza dimensões e variáveis de viewport iniciais na VM
    Platform::updateViewport(vm);
  } catch (JavaThrow& jt) {
    boot_log("[Init] Exceção Java durante inicialização: %s\n", describeThrowable(vm, jt.ex).c_str());
    tctx = nullptr;
    vm.gilUnlock();
    Platform::shutdown();
    if (s_bootLog) fclose(s_bootLog);
    return 1;
  } catch (const std::exception& e) {
    boot_log("[Init] std::exception durante inicialização: %s\n", e.what());
    tctx = nullptr;
    vm.gilUnlock();
    Platform::shutdown();
    if (s_bootLog) fclose(s_bootLog);
    return 1;
  } catch (...) {
    boot_log("[Init] Exceção desconhecida durante inicialização!\n");
    tctx = nullptr;
    vm.gilUnlock();
    Platform::shutdown();
    if (s_bootLog) fclose(s_bootLog);
    return 1;
  }
  tctx = nullptr;
  vm.gilUnlock();

  boot_log("[Game] Loop principal iniciado. Bom jogo!\n");

#ifndef __SWITCH__
  auto saveBMP = [](const char* filename, const uint32_t* pixels, int w, int h) {
    uint8_t header[54] = {
      'B', 'M',
      0, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
      40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      1, 0, 32, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    int sz = 54 + w * h * 4;
    header[2] = (uint8_t)(sz & 0xFF); header[3] = (uint8_t)((sz >> 8) & 0xFF);
    header[4] = (uint8_t)((sz >> 16) & 0xFF); header[5] = (uint8_t)((sz >> 24) & 0xFF);
    header[18] = (uint8_t)(w & 0xFF); header[19] = (uint8_t)((w >> 8) & 0xFF);
    int nh = -h;
    header[22] = (uint8_t)(nh & 0xFF); header[23] = (uint8_t)((nh >> 8) & 0xFF);
    header[24] = (uint8_t)((nh >> 16) & 0xFF); header[25] = (uint8_t)((nh >> 24) & 0xFF);
    FILE* fp = fopen(filename, "wb");
    if (fp) {
      fwrite(header, 1, 54, fp);
      fwrite(pixels, 4, w * h, fp);
      fclose(fp);
    }
  };
#endif

  int frameCount = 0;

  // Loop principal de renderização e eventos
  while (Platform::pollEvents(vm)) {
    vm.gilLock();
    tctx = &mainCtx;

    // Executa serial runnable se agendado por callSerially
    if (g_serialRunnable) {
      Object* r = g_serialRunnable;
      g_serialRunnable = nullptr;
      try {
        Value ret[2];
        vm.invokeVirtual(r, "run:()V", nullptr, 0, ret);
      } catch (JavaThrow& jt) {
        boot_log("[serialRunnable] Exceção: %s\n", describeThrowable(vm, jt.ex).c_str());
      }
    }

    // No modo autoStart, simula confirmação de som e avanço das cutscenes
    if (autoStart && g_display && g_display->current) {
      if (frameCount == 45 || frameCount == 85) {
        Value args[1]; args[0].i = 53; Value ret[2];
        try {
          vm.invokeVirtual(g_display->current, "keyPressed:(I)V", args, 1, ret);
          vm.invokeVirtual(g_display->current, "keyReleased:(I)V", args, 1, ret);
        } catch (JavaThrow& jt) {
          boot_log("[AutoTest] Excecao: %s\n", describeThrowable(vm, jt.ex).c_str());
        }
      } else if (autoStart && frameCount >= 125 && frameCount <= 220 && frameCount % 6 == 0) {
        Value args[1]; args[0].i = 53; Value ret[2];
        try {
          vm.invokeVirtual(g_display->current, "keyPressed:(I)V", args, 1, ret);
          vm.invokeVirtual(g_display->current, "keyReleased:(I)V", args, 1, ret);
        } catch (JavaThrow& jt) {
          boot_log("[AutoTest] Excecao: %s\n", describeThrowable(vm, jt.ex).c_str());
        }
      }
    }

    // Renderiza quadro do Canvas ativo
    if (g_display && g_display->current) {
      g_screenGraphics->resetClip();
      g_screenGraphics->transX = 0;
      g_screenGraphics->transY = 0;
      Value args[1];
      args[0].o = g_screenGraphics;
      Value ret[2];
      try {
        vm.invokeVirtual(g_display->current, "paint:(Ljavax/microedition/lcdui/Graphics;)V", args, 1, ret);
      } catch (JavaThrow& jt) {
        boot_log("[paint] Exceção: %s\n", describeThrowable(vm, jt.ex).c_str());
      }
    }

    tctx = nullptr;
    vm.gilUnlock();

    // Apresenta tela na janela SDL
    Platform::present();

    frameCount++;
#if defined(HL_DEV_SCREENSHOTS) && !defined(__SWITCH__) && !defined(__APPLE__)
    if (frameCount == 1 || (frameCount % 30 == 0 && frameCount <= 1200)) {
      char fname[64];
      snprintf(fname, sizeof(fname), "screenshot_frame_%d.bmp", frameCount);
      saveBMP(fname, g_screenBuffer, g_screenWidth, g_screenHeight);
      printf("[Frame %d] Salvo screenshot %s (current Canvas: %s)\n",
             frameCount, fname, (g_display && g_display->current) ? g_display->current->cls->name.c_str() : "none");
    }
#endif

    if (maxFrames > 0 && frameCount >= maxFrames) {
      boot_log("[Test] Limite de %d frames atingido. Concluindo execucao...\n", maxFrames);
      break;
    }

    // Controle de taxa de quadros de alta precisão (30 FPS Fluido / Padrão vs 15 FPS Nostalgia J2ME)
    Platform::framePacerWait();
  }

  boot_log("[Game] Encerrando graciosamente...\n");
  Platform::shutdown();
  if (s_bootLog) {
    fclose(s_bootLog);
    s_bootLog = nullptr;
  }
  return 0;
}
