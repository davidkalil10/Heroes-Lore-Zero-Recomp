// platform_sdl.cpp — backend SDL2 com renderização 240x320 escalada, áudio SDL_mixer e mapeamento de teclado
#include "platform.h"
#include "updater.h"
#include "cloud_save.h"
#include "midi_synth.h"
#include "midp/midp.h"
#include "vm/vm.h"

#if defined(__has_include)
  #if __has_include(<SDL2/SDL.h>)
    #include <SDL2/SDL.h>
  #else
    #include <SDL.h>
  #endif
  #if __has_include(<SDL2/SDL_mixer.h>)
    #include <SDL2/SDL_mixer.h>
  #elif __has_include(<SDL_mixer.h>)
    #include <SDL_mixer.h>
  #endif
#else
  #include <SDL.h>
  #include <SDL_mixer.h>
#endif
#include <cstdio>
#include <algorithm>
#include <vector>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <atomic>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <SDL_syswm.h>
#endif

#ifdef __SWITCH__
#if defined(__has_include)
  #if __has_include(<switch.h>)
    #include <switch.h>
  #endif
#else
  #include <switch.h>
#endif
#endif

#ifdef __APPLE__
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#define HL_IOS 1
#endif
#endif

#if defined(__SWITCH__) || defined(__linux__) || defined(__unix__) || defined(__APPLE__)
#include <sys/stat.h>
#include <sys/types.h>
#endif

namespace hl {

std::string describeThrowable(VM& vm, Object* ex);

static SDL_Window* s_window = nullptr;
static SDL_Renderer* s_renderer = nullptr;
static SDL_Texture* s_screenTexture = nullptr;
static bool s_quit = false;
static std::string s_executablePath = "";
static std::string s_currentLanguage = "pt"; // "pt", "en", "it", "es"

void Platform::setExecutablePath(const std::string& path) { s_executablePath = path; }
std::string Platform::getExecutablePath() { return s_executablePath; }
void Platform::requestQuit() { s_quit = true; }

static std::vector<SDL_GameController*> s_controllers;
static bool s_ltHeld = false;
static bool s_rtHeld = false;

static int mapKey(SDL_Keycode k) {
  switch (k) {
    // -------------------------------------------------------------
    // 1. Movimentação: 2, 4, 6, 8 do jogo original -> WASD e Setas
    // -------------------------------------------------------------
    case SDLK_UP:    case SDLK_w: return -1; // Cima (original '2')
    case SDLK_DOWN:  case SDLK_s: return -2; // Baixo (original '8')
    case SDLK_LEFT:  case SDLK_a: return -3; // Esquerda (original '4')
    case SDLK_RIGHT: case SDLK_d: return -4; // Direita (original '6')

    // -------------------------------------------------------------
    // 2. Ação / Ataque: 5 do jogo original -> Space e Enter
    // -------------------------------------------------------------
    case SDLK_SPACE: case SDLK_RETURN: case SDLK_KP_ENTER:
      return 53; // '5' / Action / Attack / Talk / Confirm

    // -------------------------------------------------------------
    // 3. L do jogo original -> Q e Tab (Left Softkey / Menu J2ME)
    // -------------------------------------------------------------
    case SDLK_q: case SDLK_TAB: case SDLK_l:
      return -6; // LSK (Left Softkey / Menu de Opções / Ações J2ME)

    // -------------------------------------------------------------
    // 4. R do jogo original -> E, Esc e Backspace (Right Softkey / Status / Cancelar / Voltar)
    // -------------------------------------------------------------
    case SDLK_e: case SDLK_ESCAPE: case SDLK_BACKSPACE: case SDLK_r:
      return -7; // RSK (Right Softkey / Status / Cancelar / Voltar)

    // -------------------------------------------------------------
    // 5. Skills do jogo original acima do WASD: 1, 3, 7 -> Teclas 1, 2, 3
    // -------------------------------------------------------------
    case SDLK_1: return 49; // Tecla 1 -> Habilidade 1 (original '1')
    case SDLK_2: return 51; // Tecla 2 -> Habilidade 2 (original '3')
    case SDLK_3: return 55; // Tecla 3 -> Habilidade 3 / Ataque Forte (original '7')

    // -------------------------------------------------------------
    // 6. # do jogo original -> Tecla 4 acima do WASD (Poção MP / Pular Diálogo)
    // -------------------------------------------------------------
    case SDLK_4: case SDLK_HASH: case SDLK_t: case SDLK_h: case SDLK_n: case SDLK_p: case SDLK_PERIOD: case SDLK_RIGHTBRACKET:
      return 35; // '#' (Poção MP / Pular Diálogos e Cutscenes)

    // -------------------------------------------------------------
    // 7. 0 do jogo original -> Tecla 5 acima do WASD (Poção HP / Minimapa)
    // -------------------------------------------------------------
    case SDLK_5: case SDLK_0: case SDLK_m:
      return 48; // '0' (Poção HP / Minimapa da Região)

    // -------------------------------------------------------------
    // 8. 9 do jogo original -> Tecla 6 acima do WASD (Skill 4 / Item Rápido)
    // -------------------------------------------------------------
    case SDLK_6: case SDLK_9: case SDLK_f:
      return 57; // '9' (Slot 4 de Habilidade do HUD)

    // -------------------------------------------------------------
    // 9. Comandos Especiais e Alternativos
    // -------------------------------------------------------------
    case SDLK_7: case SDLK_ASTERISK: case SDLK_KP_MULTIPLY: return 42; // '*' / Tecla 7 acima do WASD
    case SDLK_c: return -8; // 'C' -> Clear (CLR) / Menu do Herói
    case SDLK_LEFTBRACKET: case SDLK_COMMA: return -101; // Poção Anterior (Scroll)

    // -------------------------------------------------------------
    // 10. Teclado Numérico (NumPad) — Emulação 1:1 Fiel do Celular Original
    // -------------------------------------------------------------
    case SDLK_KP_0: return 48; // NumPad 0 -> '0'
    case SDLK_KP_1: return 49; // NumPad 1 -> '1'
    case SDLK_KP_2: return 50; // NumPad 2 -> '2' (Cima)
    case SDLK_KP_3: return 51; // NumPad 3 -> '3'
    case SDLK_KP_4: return 52; // NumPad 4 -> '4' (Esquerda)
    case SDLK_KP_5: return 53; // NumPad 5 -> '5' (Atacar / Ação)
    case SDLK_KP_6: return 54; // NumPad 6 -> '6' (Direita)
    case SDLK_KP_7: return 55; // NumPad 7 -> '7'
    case SDLK_KP_8: return 56; // NumPad 8 -> '8' (Baixo)
    case SDLK_KP_9: return 57; // NumPad 9 -> '9'
    case SDLK_KP_HASH: return 35; // NumPad # -> '#'

    default: return 0;
  }
}

static int mapControllerButton(Uint8 btn) {
  switch (btn) {
    // D-Pad
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return -1;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return -2;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return -3;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return -4;

    // Botões de Ação Frontais
#ifdef __SWITCH__
    // No Nintendo Switch (Layout Nintendo / Rótulos Físicos):
    // SDL mapeia os botões pelo layout posicional Xbox:
    // SDL_CONTROLLER_BUTTON_B é a posição física Leste (o botão "A" do Switch).
    // SDL_CONTROLLER_BUTTON_A é a posição física Sul (o botão "B" do Switch).
    // SDL_CONTROLLER_BUTTON_Y é a posição física Norte (o botão "X" do Switch).
    // SDL_CONTROLLER_BUTTON_X é a posição física Oeste (o botão "Y" do Switch).
    case SDL_CONTROLLER_BUTTON_B: return 53; // Switch A físico (leste) -> Atacar / Interagir / Confirmar ('5')
    case SDL_CONTROLLER_BUTTON_A: return -7; // Switch B físico (sul) -> Cancelar / Voltar em menus (-7)
    case SDL_CONTROLLER_BUTTON_Y: return 49; // Switch X físico (norte) -> Habilidade 1 ('1')
    case SDL_CONTROLLER_BUTTON_X: return 51; // Switch Y físico (oeste) -> Habilidade 2 ('3')
#else
    // Xbox / PlayStation / PC padrão:
    case SDL_CONTROLLER_BUTTON_A: return 53; // A (Xbox) / X (PS) -> Atacar com Arma / Interagir / Confirmar ('5')
    case SDL_CONTROLLER_BUTTON_B: return -7; // B (Xbox) / O (PS) -> Cancelar / Voltar em menus (-7)
    case SDL_CONTROLLER_BUTTON_X: return 49; // X (Xbox) / Quad (PS) -> Habilidade 1 ('1')
    case SDL_CONTROLLER_BUTTON_Y: return 51; // Y (Xbox) / Tri (PS) -> Habilidade 2 ('3')
#endif

    // Botões de Ombro (Shoulders)
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return 55;  // L1 / LB / L -> Habilidade 3 ('7')
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return 57; // R1 / RB / R -> Habilidade 4 ('9')

    // Menus de Sistema e Mapa
    case SDL_CONTROLLER_BUTTON_START: return -6; // Start / + -> Menu Principal do Jogo (LSK = -6)
    case SDL_CONTROLLER_BUTTON_BACK: return 42;  // Back / Select / - -> Minimapa da Região ('*' = 42)

    // Cliques dos Analógicos
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return 42;  // L3 -> Minimapa da Região ('*' = 42)
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return 35; // R3 -> Ciclar Poção / Pular Diálogo ('#' = 35)

    default: return 0;
  }
}

// =============================================================
// Passo 7: Molduras Temáticas (Bezels), Aspect Ratio e FPS Limiter
// =============================================================
enum BezelMode {
  BEZEL_ZERO = 0,
  BEZEL_SLATE = 1,
  BEZEL_BLACK = 2,
  BEZEL_COUNT = 3
};
constexpr BezelMode BEZEL_SOLTIA = BEZEL_ZERO;

enum AspectMode {
  ASPECT_AUTO = 0,       // Auto: dinâmico pela orientação da tela (Horizontal -> 16:9, Vertical -> 3:4)
  ASPECT_ORIGINAL = 1,   // 3:4 Original com Molduras de Heroes Lore: Zero
  ASPECT_WIDESCREEN = 2, // 16:9 True Widescreen (Expansão Real de Viewport)
  ASPECT_COUNT = 3
};

static BezelMode s_bezelMode = BEZEL_ZERO;
static int s_targetFps = 30; // 30 (padrão fluido) ou 15 (nostalgia J2ME original)
static AspectMode s_aspectMode = ASPECT_AUTO;
static bool s_isFullscreen = false;
static int s_savedWinW = 0;
static int s_savedWinH = 0;
static int s_screenRotation = 0;
static uint64_t s_frameStartCounter = 0;
static VM* s_lastVm = nullptr;
static unsigned long s_mainThreadId = 0;
static std::atomic<int> s_pendingAspectWidth{-1};

static int determineTargetWidth(AspectMode mode) {
  if (mode == ASPECT_ORIGINAL) {
    return SCREEN_W_ORIGINAL;
  }
  if (mode == ASPECT_WIDESCREEN) {
    return SCREEN_W_WIDESCREEN;
  }
  // ASPECT_AUTO:
  int winW = 0, winH = 0;
  if (s_window) {
    SDL_GetWindowSize(s_window, &winW, &winH);
  }
#ifdef __SWITCH__
  if (s_screenRotation != 0) {
    winW = 720;
    winH = 1280;
  }
#endif
  if (winW <= 0 || winH <= 0) {
    return SCREEN_W_WIDESCREEN;
  }
  return (winW >= winH) ? SCREEN_W_WIDESCREEN : SCREEN_W_ORIGINAL;
}

static void applyAspectWidth(int newWidth, VM* pVm);

static void setVmStaticInt(VM& vm, const std::string& className, const std::string& fieldName, int32_t val) {
  auto it = vm.classes.find(className);
  if (it == vm.classes.end()) return;
  ClassInfo* cls = it->second;
  FieldInfo* targetField = nullptr;

  std::vector<std::string> candidateNames = { fieldName };
  if (fieldName.rfind("var_int_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(8)); // "var_int_a" -> "a"
  } else if (fieldName.rfind("var_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(4));
  }

  for (const auto& name : candidateNames) {
    for (auto& f : cls->fields) {
      if (f.name == name && f.desc == "I" && f.isStatic) {
        targetField = &f;
        break;
      }
    }
    if (targetField) break;
  }

  if (targetField && targetField->isStatic && targetField->index >= 0 && targetField->index < (int)cls->statics.size()) {
    int32_t oldVal = cls->statics[targetField->index].i;
    cls->statics[targetField->index].i = val;
    printf("[Viewport] %s.%s:I (%d -> %d)\n", className.c_str(), targetField->name.c_str(), oldVal, val);
  }
}

static void setVmStaticShort(VM& vm, const std::string& className, const std::string& fieldName, int16_t val) {
  auto it = vm.classes.find(className);
  if (it == vm.classes.end()) return;
  ClassInfo* cls = it->second;
  FieldInfo* targetField = nullptr;

  std::vector<std::string> candidateNames = { fieldName };
  if (fieldName.rfind("var_short_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(10));
  } else if (fieldName.rfind("var_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(4));
  }

  for (const auto& name : candidateNames) {
    for (auto& f : cls->fields) {
      if (f.name == name && f.desc == "S" && f.isStatic) {
        targetField = &f;
        break;
      }
    }
    if (targetField) break;
  }

  if (targetField && targetField->isStatic && targetField->index >= 0 && targetField->index < (int)cls->statics.size()) {
    cls->statics[targetField->index].i = val;
  }
}

static void setVmStaticBool(VM& vm, const std::string& className, const std::string& fieldName, bool val) {
  auto it = vm.classes.find(className);
  if (it == vm.classes.end()) return;
  ClassInfo* cls = it->second;
  FieldInfo* targetField = nullptr;

  std::vector<std::string> candidateNames = { fieldName };
  if (fieldName.rfind("var_boolean_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(12));
  } else if (fieldName.rfind("var_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(4));
  }

  for (const auto& name : candidateNames) {
    for (auto& f : cls->fields) {
      if (f.name == name && f.desc == "Z" && f.isStatic) {
        targetField = &f;
        break;
      }
    }
    if (targetField) break;
  }

  if (targetField && targetField->isStatic && targetField->index >= 0 && targetField->index < (int)cls->statics.size()) {
    cls->statics[targetField->index].i = val ? 1 : 0;
  }
}

static void setVmStaticByte(VM& vm, const std::string& className, const std::string& fieldName, int8_t val) {
  auto it = vm.classes.find(className);
  if (it == vm.classes.end()) return;
  ClassInfo* cls = it->second;
  FieldInfo* targetField = nullptr;

  std::vector<std::string> candidateNames = { fieldName };
  if (fieldName.rfind("var_byte_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(9));
  } else if (fieldName.rfind("var_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(4));
  }

  for (const auto& name : candidateNames) {
    for (auto& f : cls->fields) {
      if (f.name == name && f.desc == "B" && f.isStatic) {
        targetField = &f;
        break;
      }
    }
    if (targetField) break;
  }

  if (targetField && targetField->isStatic && targetField->index >= 0 && targetField->index < (int)cls->statics.size()) {
    cls->statics[targetField->index].i = val;
  }
}

static int32_t getVmStaticInt(VM& vm, const std::string& className, const std::string& fieldName, int32_t defVal = 0) {
  auto it = vm.classes.find(className);
  if (it == vm.classes.end()) return defVal;
  ClassInfo* cls = it->second;
  FieldInfo* targetField = nullptr;

  std::vector<std::string> candidateNames = { fieldName };
  if (fieldName.rfind("var_int_", 0) == 0) candidateNames.push_back(fieldName.substr(8));
  else if (fieldName.rfind("var_", 0) == 0) candidateNames.push_back(fieldName.substr(4));

  for (const auto& name : candidateNames) {
    for (auto& f : cls->fields) {
      if (f.name == name && f.desc == "I" && f.isStatic) {
        targetField = &f;
        break;
      }
    }
    if (targetField) break;
  }
  if (targetField && targetField->isStatic && targetField->index >= 0 && targetField->index < (int)cls->statics.size()) {
    return cls->statics[targetField->index].i;
  }
  return defVal;
}

static void setVmInstanceBool(Object* obj, const std::string& fieldName, bool val) {
  if (!obj || obj->kind != K_INST || !obj->cls) return;
  Instance* inst = static_cast<Instance*>(obj);
  ClassInfo* cls = obj->cls;
  FieldInfo* targetField = nullptr;

  std::vector<std::string> candidateNames = { fieldName };
  if (fieldName.rfind("var_boolean_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(12)); // "var_boolean_e" -> "e"
  } else if (fieldName.rfind("var_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(4));
  }

  // Percorre toda a hierarquia de classes (incluindo superclasses como cb)
  for (ClassInfo* cur = cls; cur; cur = cur->super) {
    for (const auto& name : candidateNames) {
      for (auto& f : cur->fields) {
        if (f.name == name && f.desc == "Z" && !f.isStatic) {
          targetField = &f;
          break;
        }
      }
      if (targetField) break;
    }
    if (targetField) break;
  }

  if (targetField && !targetField->isStatic && targetField->index >= 0 && targetField->index < (int)inst->f.size()) {
    inst->f[targetField->index].i = val ? 1 : 0;
  }
}

[[maybe_unused]] static void setVmInstanceShort(Object* obj, const std::string& fieldName, int16_t val) {
  if (!obj || obj->kind != K_INST || !obj->cls) return;
  Instance* inst = static_cast<Instance*>(obj);
  ClassInfo* cls = obj->cls;
  FieldInfo* targetField = nullptr;

  std::vector<std::string> candidateNames = { fieldName };
  if (fieldName.rfind("var_short_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(10));
  } else if (fieldName.rfind("var_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(4));
  }

  for (ClassInfo* cur = cls; cur; cur = cur->super) {
    for (const auto& name : candidateNames) {
      for (auto& f : cur->fields) {
        if (f.name == name && f.desc == "S" && !f.isStatic) {
          targetField = &f;
          break;
        }
      }
      if (targetField) break;
    }
    if (targetField) break;
  }

  if (targetField && !targetField->isStatic && targetField->index >= 0 && targetField->index < (int)inst->f.size()) {
    inst->f[targetField->index].i = val;
  }
}

static void setVmInstanceInt(Object* obj, const std::string& fieldName, int32_t val) {
  if (!obj || obj->kind != K_INST || !obj->cls) return;
  Instance* inst = static_cast<Instance*>(obj);
  ClassInfo* cls = obj->cls;
  FieldInfo* targetField = nullptr;

  std::vector<std::string> candidateNames = { fieldName };
  if (fieldName.rfind("var_int_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(8));
  } else if (fieldName.rfind("var_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(4));
  }

  for (ClassInfo* cur = cls; cur; cur = cur->super) {
    for (const auto& name : candidateNames) {
      for (auto& f : cur->fields) {
        if (f.name == name && f.desc == "I" && !f.isStatic) {
          targetField = &f;
          break;
        }
      }
      if (targetField) break;
    }
    if (targetField) break;
  }

  if (targetField && !targetField->isStatic && targetField->index >= 0 && targetField->index < (int)inst->f.size()) {
    inst->f[targetField->index].i = val;
  }
}

static void setVmStaticByteArray(VM& vm, const std::string& className, const std::string& fieldName, const std::string& text) {
  auto itCls = vm.classes.find(className);
  if (itCls == vm.classes.end()) return;
  ClassInfo* cls = itCls->second;

  std::vector<std::string> candidateNames = { fieldName };
  if (fieldName.rfind("var_byte_arr_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(13));
  } else if (fieldName.rfind("var_", 0) == 0) {
    candidateNames.push_back(fieldName.substr(4));
  }

  FieldInfo* targetField = nullptr;
  for (const auto& name : candidateNames) {
    for (auto& f : cls->fields) {
      if (f.name == name && f.desc == "[B" && f.isStatic) {
        targetField = &f;
        break;
      }
    }
    if (targetField) break;
  }

  if (targetField && targetField->isStatic && targetField->index >= 0 && targetField->index < (int)cls->statics.size()) {
    Object* obj = cls->statics[targetField->index].o;
    if (obj && obj->kind == K_ARRAY) {
      Array* arr = static_cast<Array*>(obj);
      arr->type = 'B';
      arr->len = static_cast<int32_t>(text.size());
      arr->data.assign(reinterpret_cast<const uint8_t*>(text.data()), reinterpret_cast<const uint8_t*>(text.data()) + text.size());
    } else {
      Array* arr = vm.newArray('B', static_cast<int>(text.size()));
      if (!text.empty()) {
        memcpy(arr->data.data(), text.data(), text.size());
      }
      cls->statics[targetField->index].o = arr;
    }
  }
}

void Platform::updateHardcodedLanguageStrings(VM& vm) {
  ClassInfo* rpgD = vm.findClass("rpg/d");
  if (rpgD && rpgD->initState == 0) {
    vm.initClass(rpgD);
  }

  if (s_currentLanguage == "pt") {
    setVmStaticByteArray(vm, "rpg/d", "C", "Pressione qualquer tecla para continuar");
    setVmStaticByteArray(vm, "rpg/d", "u", "Tem certeza de que deseja sair?");
    setVmStaticByteArray(vm, "rpg/d", "B", "Voce nao tem ouro suficiente.;");
    setVmStaticByteArray(vm, "rpg/d", "D", "Deseja continuar? ;O jogo sera encerrado.");
    setVmStaticByteArray(vm, "rpg/d", "s", "Ouro");
    setVmStaticByteArray(vm, "rpg/d", "k", "mais");
    setVmStaticByteArray(vm, "rpg/d", "l", "Sim");
    setVmStaticByteArray(vm, "rpg/d", "m", "Nao");
    setVmStaticByteArray(vm, "rpg/d", "v", "Sua classe atual nao permite equipar este item.");
    setVmStaticByteArray(vm, "rpg/d", "w", "Esta combinacao nao requer elementos.");
    setVmStaticByteArray(vm, "rpg/d", "x", "Selecione o livro de combinacao.");
    setVmStaticByteArray(vm, "rpg/d", "y", "Inicie ou carregue um jogo antes de comprar.");
    setVmStaticByteArray(vm, "rpg/d", "A", "Voce atingiu o nivel maximo.");
  } else {
    setVmStaticByteArray(vm, "rpg/d", "C", "Press Any Key To Continue");
    setVmStaticByteArray(vm, "rpg/d", "u", "Are you sure you want to quit?");
    setVmStaticByteArray(vm, "rpg/d", "B", "You do not have enough gold.;");
    setVmStaticByteArray(vm, "rpg/d", "D", "Do you want to continue? ;Your game will exit.");
    setVmStaticByteArray(vm, "rpg/d", "s", "Gold");
    setVmStaticByteArray(vm, "rpg/d", "k", "more");
    setVmStaticByteArray(vm, "rpg/d", "l", "yes");
    setVmStaticByteArray(vm, "rpg/d", "m", "No");
    setVmStaticByteArray(vm, "rpg/d", "v", "Your current class does not allow you to equip with this equipment.");
    setVmStaticByteArray(vm, "rpg/d", "w", "This combination does not require any elements.");
    setVmStaticByteArray(vm, "rpg/d", "x", "Please select the combination book.");
    setVmStaticByteArray(vm, "rpg/d", "y", "Please start or load a game before purchasing this item.");
    setVmStaticByteArray(vm, "rpg/d", "A", "You has reached the highest level, can no longer raise");
  }
}

static void updateJavaViewportVariables(VM& vm) {
  // 1. rpg/a: dimensões fundamentais do jogo J2ME (largura dinâmica, altura nativa 320)
  setVmStaticInt(vm, "rpg/a", "var_int_a", g_screenWidth);
  setVmStaticInt(vm, "rpg/a", "var_int_b", g_screenHeight);
  setVmStaticInt(vm, "rpg/a", "c", g_screenWidth / 2);
  setVmStaticInt(vm, "rpg/a", "d", g_screenHeight / 2);

  // 2. f: Canvas J2ME (e = largura, g = altura, f = área útil sem vpad.png)
  setVmStaticInt(vm, "f", "e", g_screenWidth);
  setVmStaticInt(vm, "f", "g", g_screenHeight);
  setVmStaticInt(vm, "f", "f", g_screenHeight);

  // 3. bs: Viewport do mapa de jogo, HUD inferior e centro de câmera
  // No construtor original:
  // j = rpg.a.var_int_a;
  // k = rpg.a.var_int_b - 33;
  // l = j - 16 >> 1;
  // m = k >> 1;
  int32_t oldBsL = getVmStaticInt(vm, "bs", "l", (240 - 16) / 2);
  int32_t newBsL = (g_screenWidth - 16) / 2;
  int32_t deltaL = newBsL - oldBsL;

  setVmStaticInt(vm, "bs", "j", g_screenWidth);
  setVmStaticInt(vm, "bs", "k", g_screenHeight - 33);
  setVmStaticInt(vm, "bs", "l", newBsL);
  setVmStaticInt(vm, "bs", "m", (g_screenHeight - 33) / 2);

  // 3b. Assegura dimensões canônicas da caixa de informações (bs.c:B = 115) e barra de vida do inimigo (bs.d:B = 49).
  // No bytecode original de bs.<clinit>:
  //   c:B = (byte)(rpg.f.b >> 1);
  //   d:B = (byte)((c:B >> 1) - 8);
  // Em 3:4 (240x320, como no celular), rpg.f.b = 230 -> c:B = 115 e d:B = 49.
  // Em 16:9 Widescreen (568x320, padrão do Nintendo Switch), rpg.f.b = 558 -> 558 >> 1 = 279.
  // Como c:B e d:B são bytes signed de 8 bits em Java (-128..127), 279 sofre overflow para 23, e d:B vira 3!
  // Isso fazia a caixinha do inimigo no Switch ser criada com apenas 23px de largura (cortada/deformada)
  // e a barra vermelha de HP ser desenhada fora da tela (X=589 > 568).
  // Travamos as dimensões estritas originais fiéis: caixa de 115px e barra de HP de 49px!
  setVmStaticByte(vm, "bs", "c", 115);
  setVmStaticByte(vm, "bs", "var_byte_c", 115);
  setVmStaticByte(vm, "bs", "d", 49);
  setVmStaticByte(vm, "bs", "var_byte_d", 49);

  // Reseta o cache de imagem var_cg_a e objeto var_cd_a de bs via bs.h() para forçar recriação na nova resolução
  ClassInfo* bsCls = vm.findClass("bs");
  if (bsCls) {
    Method* mH = vm.findMethod(bsCls, "h:()V");
    if (mH) {
      Value dummyArgs[1]; Value dummyRet[2];
      try { vm.invoke(mH, dummyArgs, dummyRet); } catch (...) {}
    }
  }

  // 4. Se a câmera di estiver ativa no mapa, desloca a câmera pelo delta do centro da tela sem saltos
  if (deltaL != 0) {
    int32_t camA = getVmStaticInt(vm, "di", "var_int_a");
    int32_t camC = getVmStaticInt(vm, "di", "var_int_c");
    setVmStaticInt(vm, "di", "var_int_a", camA + deltaL);
    setVmStaticInt(vm, "di", "var_int_c", camC + deltaL);
  }

  // 5. rpg/f e rpg/d: dimensões dos painéis de menu e janelas modais
  // No bytecode original: b = rpg.a.var_int_a - 10
  // Em 3:4 Original (240x320): menuW = 230
  // Em 16:9 Widescreen (568x320): menuW = 558 (ocupa a largura inteira da tela de forma fluida)
  int32_t menuW = g_screenWidth - 10;
  int32_t menuH = 174;
  int32_t menuX = (g_screenWidth - menuW) / 2;
  int32_t menuY = (g_screenHeight - menuH) / 2;

  setVmStaticInt(vm, "rpg/f", "a", g_screenWidth - 10);
  setVmStaticInt(vm, "rpg/f", "b", menuW);
  setVmStaticInt(vm, "rpg/f", "c", menuX);
  setVmStaticInt(vm, "rpg/f", "d", menuY);
  setVmStaticInt(vm, "rpg/f", "e", menuW);
  setVmStaticInt(vm, "rpg/f", "f", menuW - 10);
  setVmStaticInt(vm, "rpg/f", "g", menuW - 20);
  setVmStaticInt(vm, "rpg/f", "h", g_screenWidth - 20);

  setVmStaticInt(vm, "rpg/d", "e_", menuW);
  setVmStaticInt(vm, "rpg/d", "f_", menuW);
  setVmStaticInt(vm, "rpg/d", "var_int_i", menuW - 16);

  // Atualiza strings estáticas e hardcoded do jogo para o idioma ativo
  Platform::updateHardcodedLanguageStrings(vm);

  // 6. Atualiza instâncias de menus modais (subclasses de n) já instanciadas para centralizar a_ e b_
  for (Object* obj : vm.allObjs) {
    if (!obj || obj->kind != K_INST || !obj->cls) continue;
    for (ClassInfo* cur = obj->cls; cur; cur = cur->super) {
      if (cur->name == "n") {
        setVmInstanceInt(obj, "a_", menuX);
        setVmInstanceInt(obj, "b_", menuY);
        setVmInstanceBool(obj, "var_boolean_e", true);
        setVmInstanceBool(obj, "var_boolean_a", true);
        break;
      }
    }
  }

  // 7. cm: redimensiona o buffer offscreen principal var_javax_microedition_lcdui_Image_a
  // No bytecode original, cm aloca uma imagem do tamanho do Canvas.
  // Se mudamos para widescreen (568x320), o buffer de cm precisa expandir para não cortar as laterais!
  auto itCm = vm.classes.find("cm");
  if (itCm != vm.classes.end()) {
    ClassInfo* clsCm = itCm->second;
    for (auto& fld : clsCm->fields) {
      if (fld.isStatic && fld.isRef && fld.desc == "Ljavax/microedition/lcdui/Image;") {
        if (fld.index >= 0 && fld.index < (int)clsCm->statics.size()) {
          Object* imgO = clsCm->statics[fld.index].o;
          if (imgO && imgO->kind == K_IMAGE) {
            ImageObj* img = static_cast<ImageObj*>(imgO);
            if (img->width != g_screenWidth || img->height != g_screenHeight) {
              int oldW = img->width;
              int oldH = img->height;
              std::vector<uint32_t> oldPixels = std::move(img->pixels);
              img->width = g_screenWidth;
              img->height = g_screenHeight;
              img->pixels.assign(g_screenWidth * g_screenHeight, 0);
              int copyW = std::min(oldW, g_screenWidth);
              int copyH = std::min(oldH, g_screenHeight);
              for (int y = 0; y < copyH; ++y) {
                memcpy(&img->pixels[y * g_screenWidth], &oldPixels[y * oldW], copyW * sizeof(uint32_t));
              }
              if (img->graphics) {
                img->graphics->resetClip();
              }
              printf("[Viewport] cm offscreen ImageObj redimensionado para %dx%d\n", g_screenWidth, g_screenHeight);
            }
          }
        }
      }
    }
  }

  // 8. df: se a caixa de diálogo estiver aberta (var_cg_a != nullptr), redimensiona sua ImageObj com segurança SEM nulá-la
  auto itDf = vm.classes.find("df");
  if (itDf != vm.classes.end()) {
    ClassInfo* clsDf = itDf->second;
    int16_t var_short_i = 0;
    for (auto& fld : clsDf->fields) {
      if (fld.isStatic && !fld.isRef && (fld.name == "var_short_i" || fld.name == "i") && fld.desc == "S") {
        if (fld.index >= 0 && fld.index < (int)clsDf->statics.size()) {
          var_short_i = (int16_t)clsDf->statics[fld.index].i;
        }
      }
    }
    for (auto& fld : clsDf->fields) {
      if (fld.isStatic && fld.isRef && (fld.name == "var_cg_a" || fld.name == "a") && fld.desc == "Lcg;") {
        if (fld.index >= 0 && fld.index < (int)clsDf->statics.size()) {
          Object* cgObj = clsDf->statics[fld.index].o;
          if (cgObj && cgObj->kind == K_INST && cgObj->cls) {
            Instance* cgInst = static_cast<Instance*>(cgObj);
            // cg possui um campo ImageObj a (desc="Ljavax/microedition/lcdui/Image;")
            for (auto& cgFld : cgObj->cls->fields) {
              if (!cgFld.isStatic && cgFld.isRef && (cgFld.name == "a" || cgFld.name == "var_Image_a") && cgFld.desc == "Ljavax/microedition/lcdui/Image;") {
                if (cgFld.index >= 0 && cgFld.index < (int)cgInst->f.size()) {
                  Object* imgO = cgInst->f[cgFld.index].o;
                  if (imgO && imgO->kind == K_IMAGE) {
                    ImageObj* img = static_cast<ImageObj*>(imgO);
                    img->width = g_screenWidth;
                    img->height = 37;
                    img->pixels.assign(g_screenWidth * 37, 0);
                    if (!img->graphics) {
                      img->graphics = vm.alloc<GraphicsObj>(nullptr, K_GRAPHICS);
                    }
                    if (img->graphics) {
                      img->graphics->target = img;
                      img->graphics->resetClip();
                      img->graphics->setColor(0x000000);
                      if (var_short_i == 0) {
                        img->graphics->fillRect(3, 3, g_screenWidth - 6, 31);
                        img->graphics->setColor(0x3F3F3F);
                        img->graphics->drawRect(0, 0, g_screenWidth - 1, 36);
                        img->graphics->drawRect(2, 2, g_screenWidth - 5, 32);
                        img->graphics->setColor(10452799); // 0x9F7F3F
                        img->graphics->drawRect(1, 1, g_screenWidth - 3, 34);
                      } else {
                        img->graphics->fillRect(0, 0, g_screenWidth, 37);
                      }
                    }
                    printf("[Viewport] df.var_cg_a redimensionado para %dx37 com sucesso!\n", g_screenWidth);
                  }
                }
              }
            }
            // Se texto de diálogo estiver ativo, reseta o progresso para re-streamar na nova largura
            setVmStaticShort(vm, "df", "var_short_c", 0);
            setVmStaticShort(vm, "df", "var_short_d", 0);
            setVmStaticShort(vm, "df", "var_short_e", 0);
            setVmStaticShort(vm, "df", "var_short_g", -1);
            setVmStaticShort(vm, "df", "var_short_h", 0);
            setVmStaticShort(vm, "df", "c", 0);
            setVmStaticShort(vm, "df", "d", 0);
            setVmStaticShort(vm, "df", "e", 0);
            setVmStaticShort(vm, "df", "g", -1);
            setVmStaticShort(vm, "df", "h", 0);
          }
        }
      }
    }
  }

  // 9. Força redesenho completo de HUD no Canvas e classes de controle ativas
  setVmStaticBool(vm, "bs", "c", true);
  setVmStaticBool(vm, "bs", "var_boolean_c", true);
  setVmStaticBool(vm, "rpg/a", "a", true);
  setVmStaticBool(vm, "rpg/a", "var_boolean_a", true);
  setVmStaticBool(vm, "g", "var_boolean_a", true);

  if (g_display && g_display->current) {
    setVmStaticBool(vm, "f", "var_boolean_a", false);
    setVmStaticBool(vm, "f", "a", false);
    setVmInstanceBool(g_display->current, "var_boolean_a", false);
    setVmInstanceBool(g_display->current, "a", false);
  }

  // 10. Redefine o clip do Graphics principal
  if (g_screenGraphics) {
    g_screenGraphics->resetClip();
  }
}

static void forceRepaintImmediate(VM& vm) {
  if (!g_display || !g_display->current) return;
  bool needLock = !vm.isGilOwner();
  if (needLock) vm.gilLock();
  try {
    setVmStaticBool(vm, "f", "var_boolean_a", false);
    setVmStaticBool(vm, "f", "a", false);
    setVmInstanceBool(g_display->current, "var_boolean_a", false);
    setVmInstanceBool(g_display->current, "a", false);

    setVmStaticBool(vm, "g", "var_boolean_a", true);
    setVmStaticBool(vm, "g", "a", true);
    setVmStaticBool(vm, "bs", "c", true);
    setVmStaticBool(vm, "bs", "var_boolean_c", true);
    setVmStaticBool(vm, "rpg/a", "a", true);
    setVmStaticBool(vm, "rpg/a", "var_boolean_a", true);

    ClassInfo* fCls = vm.findClass("f");
    FieldInfo* fAz = fCls ? vm.findField(fCls, "var_az_a:Laz;") : nullptr;
    if (!fAz && fCls) fAz = vm.findField(fCls, "a:Laz;");
    if (fAz && fAz->isStatic && fAz->index >= 0 && fAz->index < (int)fCls->statics.size()) {
      Object* azObj = fCls->statics[fAz->index].o;
      if (azObj && azObj->kind == K_INST && azObj->cls) {
        Method* mVoidA = vm.findMethod(azObj->cls, "a:(II)V");
        if (!mVoidA) mVoidA = vm.findMethod(azObj->cls, "void_a:(II)V");
        if (mVoidA) {
          Value aArgs[2];
          aArgs[0].i = g_screenWidth;
          aArgs[1].i = g_screenHeight;
          Value aRet[2];
          vm.invokeVirtual(azObj, mVoidA->name + ":" + mVoidA->desc, aArgs, 2, aRet);
        }
      }
    }

    if (g_screenGraphics) {
      g_screenGraphics->resetClip();
      g_screenGraphics->transX = 0;
      g_screenGraphics->transY = 0;
      Value pArgs[1];
      pArgs[0].o = g_screenGraphics;
      Value pRet[2];
      vm.invokeVirtual(g_display->current, "paint:(Ljavax/microedition/lcdui/Graphics;)V", pArgs, 1, pRet);
    }

    if (s_screenTexture) {
      SDL_UpdateTexture(s_screenTexture, nullptr, g_screenBuffer, g_screenWidth * sizeof(uint32_t));
    }
  } catch (...) {}
  if (needLock) vm.gilUnlock();
}

void Platform::updateViewport(VM& vm) {
  s_lastVm = &vm;
  updateJavaViewportVariables(vm);
  forceRepaintImmediate(vm);
}

static SDL_Texture* s_texBezelZero = nullptr;
#define s_texBezelSoltia s_texBezelZero
static SDL_Texture* s_texBezelSlate = nullptr;
static SDL_Texture* s_texFontOsd = nullptr;

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

struct TtfFontState {
  bool initialized = false;
  bool available = false;
  SDL_Texture* texture = nullptr;
  stbtt_bakedchar bakedChars[224]; // Codepoints 32 a 255 (ASCII + Latin-1 Supplement: á, é, í, ó, ú, ã, õ, ç, etc.)
  float bakedSize = 48.0f;
  int atlasW = 1024;
  int atlasH = 1024;
};
static TtfFontState s_ttf;

static uint32_t decodeNextUtf8(const std::string& str, size_t& i) {
  if (i >= str.length()) return 0;
  uint8_t c = (uint8_t)str[i++];
  if (c < 0x80) return c;
  if ((c & 0xE0) == 0xC0 && i < str.length()) {
    uint8_t c2 = (uint8_t)str[i++];
    return ((c & 0x1F) << 6) | (c2 & 0x3F);
  }
  if ((c & 0xF0) == 0xE0 && i + 1 < str.length()) {
    uint8_t c2 = (uint8_t)str[i++];
    uint8_t c3 = (uint8_t)str[i++];
    return ((c & 0x0F) << 12) | ((c2 & 0x3F) << 6) | (c3 & 0x3F);
  }
  return c;
}

static bool initTtfFont(SDL_Renderer* rend) {
  if (s_ttf.initialized) return s_ttf.available;
  s_ttf.initialized = true;

  auto ttfBytes = Platform::readAsset("fonts/ui_font.ttf");
  if (ttfBytes.empty()) {
    ttfBytes = Platform::readAsset("assets/fonts/ui_font.ttf");
  }
  if (ttfBytes.empty()) {
    boot_log("[Platform] ui_font.ttf nao encontrado, usando fonte bitmap OSD como fallback.\n");
    s_ttf.available = false;
    return false;
  }

  std::vector<uint8_t> monoBitmap(s_ttf.atlasW * s_ttf.atlasH);
  int res = stbtt_BakeFontBitmap(ttfBytes.data(), 0, s_ttf.bakedSize,
                                 monoBitmap.data(), s_ttf.atlasW, s_ttf.atlasH,
                                 32, 224, s_ttf.bakedChars);
  if (res <= 0) {
    boot_log("[Platform] stbtt_BakeFontBitmap falhou (res=%d).\n", res);
    s_ttf.available = false;
    return false;
  }

  std::vector<uint8_t> rgba(s_ttf.atlasW * s_ttf.atlasH * 4);
  for (size_t i = 0; i < monoBitmap.size(); i++) {
    uint8_t a = monoBitmap[i];
    rgba[i * 4 + 0] = 255;
    rgba[i * 4 + 1] = 255;
    rgba[i * 4 + 2] = 255;
    rgba[i * 4 + 3] = a;
  }

  SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormatFrom(
      rgba.data(), s_ttf.atlasW, s_ttf.atlasH, 32, s_ttf.atlasW * 4, SDL_PIXELFORMAT_RGBA32);
  if (!surf) {
    s_ttf.available = false;
    return false;
  }

  s_ttf.texture = SDL_CreateTextureFromSurface(rend, surf);
  SDL_FreeSurface(surf);
  if (!s_ttf.texture) {
    s_ttf.available = false;
    return false;
  }

  SDL_SetTextureBlendMode(s_ttf.texture, SDL_BLENDMODE_BLEND);
  s_ttf.available = true;
  boot_log("[Platform] Fonte TrueType UI (Inter SemiBold) inicializada com sucesso!\n");
  return true;
}

static std::string s_osdMessage = "";
static uint32_t s_osdExpireTime = 0;

static void loadSettings();

#ifdef __SWITCH__
static bool s_romfsInitialized = false;
#endif

bool Platform::init(int scale) {
  s_mainThreadId = (unsigned long)SDL_ThreadID();
#ifdef __SWITCH__
  Result rc = romfsInit();
  if (R_FAILED(rc)) {
    fprintf(stderr, "[RomFS] Falha ao inicializar romfsInit: 0x%x\n", rc);
    s_romfsInitialized = false;
  } else {
    printf("[RomFS] RomFS inicializado com sucesso!\n");
    s_romfsInitialized = true;
  }
#endif
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) < 0) {
    fprintf(stderr, "Aviso: Falha ao inicializar SDL completo: %s. Tentando apenas video e eventos...\n", SDL_GetError());
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) < 0) {
      fprintf(stderr, "Erro ao inicializar SDL video: %s\n", SDL_GetError());
      return false;
    }
  }

  // Inicializa áudio
  if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) < 0) {
    fprintf(stderr, "Aviso: Mixer audio não inicializou: %s\n", Mix_GetError());
  } else {
    Mix_AllocateChannels(16);
    MidiSynth::init();
  }

#ifdef __SWITCH__
  s_window = SDL_CreateWindow(
      "Heroes Lore: Zero",
      0, 0,
      1280, 720,
      0);
  if (!s_window) {
    s_window = SDL_CreateWindow(
        "Heroes Lore: Zero",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        1280, 720,
        SDL_WINDOW_FULLSCREEN);
  }
#elif defined(HL_IOS)
  s_window = SDL_CreateWindow(
      "Heroes Lore: Zero",
      SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
      0, 0,
      SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_ALLOW_HIGHDPI);
#else
  loadSettings();
  if (s_savedWinW == 540 && s_savedWinH == 960) {
    s_savedWinW = 0;
    s_savedWinH = 0;
  }
  int defaultW = (s_aspectMode == ASPECT_ORIGINAL) ? 540 : 1280;
  int defaultH = 720;
  int winW = (s_savedWinW >= 240) ? s_savedWinW : defaultW;
  int winH = (s_savedWinH >= 320) ? s_savedWinH : defaultH;

  s_window = SDL_CreateWindow(
      "Heroes Lore: Zero (Native Recomp)",
      SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
      winW, winH,
      SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
#endif
  if (!s_window) {
    fprintf(stderr, "Erro ao criar janela: %s\n", SDL_GetError());
    return false;
  }

#if !defined(__SWITCH__) && !defined(__ANDROID__) && !defined(HL_IOS)
  // Configura ícone da janela no desktop (Windows e Linux)
  auto iconBytes = Platform::readAsset("ui/app_icon.rgba");
  if (iconBytes.size() >= 8) {
    uint32_t iconW = *(const uint32_t*)(iconBytes.data());
    uint32_t iconH = *(const uint32_t*)(iconBytes.data() + 4);
    SDL_Surface* iconSurf = SDL_CreateRGBSurfaceWithFormatFrom(
        (void*)(iconBytes.data() + 8), iconW, iconH, 32, iconW * 4, SDL_PIXELFORMAT_RGBA32);
    if (iconSurf) {
      SDL_SetWindowIcon(s_window, iconSurf);
      SDL_FreeSurface(iconSurf);
    }
  }
#endif

  // Configura hints antes de criar renderizador e texturas
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); // Pixel-perfect nearest neighbor
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");   // Desativa cliques de mouse sintéticos ao tocar na tela
  SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");   // Desativa toques sintéticos a partir de mouse

#ifdef _WIN32
  // Prioriza direct3d11 no Windows para estabilidade moderna de GPU
  SDL_SetHint(SDL_HINT_RENDER_DRIVER, "direct3d11");
#endif
  s_renderer = SDL_CreateRenderer(
      s_window, -1,
      SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!s_renderer) {
#ifndef __SWITCH__
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengl");
#else
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2");
#endif
    s_renderer = SDL_CreateRenderer(s_window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  }
  if (!s_renderer) {
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "");
    s_renderer = SDL_CreateRenderer(s_window, -1, SDL_RENDERER_ACCELERATED);
  }
  if (!s_renderer) {
    s_renderer = SDL_CreateRenderer(s_window, -1, SDL_RENDERER_SOFTWARE);
  }
  if (!s_renderer) {
    fprintf(stderr, "Erro ao criar renderizador: %s\n", SDL_GetError());
    return false;
  }

  // Textura streaming dinâmica com resolução nativa (240x320 clássico, 568x320 widescreen ou auto)
  g_screenWidth = determineTargetWidth(s_aspectMode);
  g_screenHeight = SCREEN_HEIGHT;

  s_screenTexture = SDL_CreateTexture(
      s_renderer,
      SDL_PIXELFORMAT_ARGB8888,
      SDL_TEXTUREACCESS_STREAMING,
      g_screenWidth, g_screenHeight);
  if (!s_screenTexture) {
    fprintf(stderr, "Erro ao criar textura de tela: %s\n", SDL_GetError());
    return false;
  }
  SDL_SetTextureBlendMode(s_screenTexture, SDL_BLENDMODE_NONE);

  SDL_RaiseWindow(s_window);
#ifdef _WIN32
  SDL_SysWMinfo wm;
  SDL_VERSION(&wm.version);
  if (SDL_GetWindowWMInfo(s_window, &wm)) {
    HWND hwnd = wm.info.win.window;
    ShowWindow(hwnd, SW_SHOWNORMAL);
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd);
    printf("[SDL] Win32 HWND: %p (janela trazida para o primeiro plano)\n", (void*)hwnd);
  }
#endif
  printf("[SDL] Driver de Video: %s, Audio: %s\n", SDL_GetCurrentVideoDriver(), SDL_GetCurrentAudioDriver());
  SDL_RendererInfo rinfo;
  if (SDL_GetRendererInfo(s_renderer, &rinfo) == 0) {
    printf("[SDL] Renderer: %s (flags: 0x%X)\n", rinfo.name, rinfo.flags);
  }

  // Inicializa controles conectados no momento do boot
  int numJoysticks = SDL_NumJoysticks();
  for (int i = 0; i < numJoysticks; i++) {
    if (SDL_IsGameController(i)) {
      SDL_GameController* pad = SDL_GameControllerOpen(i);
      if (pad) {
        s_controllers.push_back(pad);
        printf("[Gamepad] Controle detectado na inicializacao: %s\n", SDL_GameControllerName(pad));
        SDL_GameControllerRumble(pad, 0x3000, 0x3000, 120);
      }
    }
  }

  // Carrega preferências do usuário (Bezel, FPS, Aspect, Fullscreen)
  loadSettings();
#if !defined(__SWITCH__) && !defined(HL_IOS)
  if (s_isFullscreen) {
    SDL_SetWindowFullscreen(s_window, SDL_WINDOW_FULLSCREEN_DESKTOP);
  }
#endif
  s_frameStartCounter = SDL_GetPerformanceCounter();
#if defined(__ANDROID__) || defined(HL_IOS)
  Platform::showOsdMessage("Heroes Lore: Zero\nPort Nativo Mobile [PT-BR]");
#elif defined(__SWITCH__)
  Platform::showOsdMessage("Heroes Lore: Zero\n[R3: FPS | Sel+Start: 16:9 | Sel+R3: Moldura]");
#else
  Platform::showOsdMessage("Heroes Lore: Zero\n[F4: Nuvem | F5: Moldura | F6: FPS | F7: 16:9 | F9: Atualizar | F11: Tela Cheia]");
#endif

  // Inicializa o subsistema de Cloud Save (Google Drive)
  CloudSave::init();

  // Inicializa o subsistema de atualização OTA e dispara checagem em background
  Updater::init();
  Updater::checkAsync(false);

  return true;
}

static int s_activeDirection = 0;
static uint32_t s_directionPressTime = 0;
static uint32_t s_directionLastRepeatTime = 0;

static bool isDirectionKey(int key) {
  return key == -1 || key == -2 || key == -3 || key == -4 ||
         key == 50 || key == 52 || key == 54 || key == 56;
}

static int getGamepadHeldDirection() {
  for (auto* pad : s_controllers) {
    if (!pad) continue;
    // D-Pad
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP)) return -1;
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) return -2;
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) return -3;
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) return -4;

    // Analog Stick Esquerdo (Left X & Y)
    int16_t ax = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
    int16_t ay = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
    const int16_t DEADZONE = 12000;
    if (std::abs(ax) > DEADZONE || std::abs(ay) > DEADZONE) {
      if (std::abs(ax) > std::abs(ay)) {
        return (ax < 0) ? -3 : -4; // Left / Right
      } else {
        return (ay < 0) ? -1 : -2; // Up / Down
      }
    }
  }
  return 0;
}

// --- Texturas e Layout do Gamepad Virtual (Console Handheld UI) ---
static SDL_Texture* s_texDpadBase = nullptr;
static SDL_Texture* s_texDpadArrowActive = nullptr;
static SDL_Texture* s_texBtn5 = nullptr;
static SDL_Texture* s_texBtn1 = nullptr;
static SDL_Texture* s_texBtn3 = nullptr;
static SDL_Texture* s_texBtn7 = nullptr;
static SDL_Texture* s_texBtn9 = nullptr;
static SDL_Texture* s_texBtnMenu = nullptr;
static SDL_Texture* s_texBtnMap = nullptr;
static SDL_Texture* s_texBtnBack = nullptr;
static SDL_Texture* s_texBtnRsk = nullptr;
static SDL_Texture* s_texBtnRskRound = nullptr;
static SDL_Texture* s_texBtnPrev = nullptr;
static SDL_Texture* s_texBtnNext = nullptr;
static SDL_Texture* s_texBtnEyeOpen = nullptr;
static SDL_Texture* s_texBtnEyeClosed = nullptr;
static SDL_Texture* s_texBtnRotate = nullptr;
static SDL_Texture* s_texBtnAspect = nullptr;
static SDL_Texture* s_texBtnFps = nullptr;
static SDL_Texture* s_texBtnGlow = nullptr;
static bool s_gamepadTexturesLoaded = false;

// Estado de combos do Gamepad fisico (Select+Start = Widescreen, Select+R3 = Bezel, R3 = Turbo FPS)
static bool s_selectButtonHeld = false;
static bool s_selectUsedInCombo = false;
static bool s_startUsedInCombo = false;

static const int KEY_TOGGLE_TOUCH_UI = -999;
static const int KEY_TOGGLE_ORIENTATION = -998;
static const int KEY_TOGGLE_TOUCH_ASPECT = -997;
static const int KEY_TOGGLE_TOUCH_FPS = -996;

// Orientação de tela no Switch (s_screenRotation declarada no topo):
// 0 = Paisagem horizontal normal (1280x720)
// 1 = Retrato vertical (TATE 90° CW, 720x1280)
// 2 = Retrato vertical invertido (TATE 270° CCW / Flip Grip, 720x1280)
static SDL_Texture* s_rotateTarget = nullptr;

struct ActiveFinger {
  SDL_FingerID id;
  int key;
};

static std::vector<ActiveFinger> s_activeFingers;
static int s_touchHeldDirection = 0;
#if defined(__ANDROID__) || defined(HL_IOS)
static bool s_touchOverlayEnabled = true;
#else
static bool s_touchOverlayEnabled = false;
#endif

// Passo 10: Localização e Idiomas

static bool isTouchKeyHeld(int key) {
  for (const auto& f : s_activeFingers) {
    if (f.key == key) return true;
  }
  return false;
}

static SDL_Texture* loadRgbaTexture(const char* name) {
  auto bytes = Platform::readAsset(std::string("ui/") + name + ".rgba");
  if (bytes.size() < 8) return nullptr;
  uint32_t w = *(const uint32_t*)(bytes.data());
  uint32_t h = *(const uint32_t*)(bytes.data() + 4);
  if (bytes.size() < 8 + (size_t)w * h * 4) return nullptr;

  SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormatFrom(
      (void*)(bytes.data() + 8), w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32);
  if (!surf) return nullptr;

  SDL_Texture* tex = SDL_CreateTextureFromSurface(s_renderer, surf);
  SDL_FreeSurface(surf);
  if (tex) {
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
  }
  return tex;
}

static void loadSettings() {
  std::string path = Platform::getStorageDir() + "/hl_settings.ini";
  FILE* f = fopen(path.c_str(), "r");
  if (!f) return;
  char line[256];
  while (fgets(line, sizeof(line), f)) {
    int val = 0;
    char strVal[64] = {0};
    if (sscanf(line, "language=%63s", strVal) == 1) {
      if (strcmp(strVal, "pt") == 0 || strcmp(strVal, "en") == 0 ||
          strcmp(strVal, "it") == 0 || strcmp(strVal, "es") == 0) {
        s_currentLanguage = strVal;
      }
    } else if (sscanf(line, "bezel_mode=%d", &val) == 1) {
      if (val >= 0 && val < BEZEL_COUNT) s_bezelMode = static_cast<BezelMode>(val);
    } else if (sscanf(line, "target_fps=%d", &val) == 1) {
      if (val == 15 || val == 30) s_targetFps = val;
      else s_targetFps = 30;
    } else if (sscanf(line, "aspect_mode=%d", &val) == 1) {
      if (val >= 0 && val < ASPECT_COUNT) s_aspectMode = static_cast<AspectMode>(val);
    } else if (sscanf(line, "fullscreen=%d", &val) == 1) {
      s_isFullscreen = (val != 0);
    } else if (sscanf(line, "window_w=%d", &val) == 1) {
      if (val >= 240) s_savedWinW = val;
    } else if (sscanf(line, "window_h=%d", &val) == 1) {
      if (val >= 320) s_savedWinH = val;
    }
  }
  fclose(f);
  if (s_savedWinW == 540 && s_savedWinH == 960) {
    s_savedWinW = 0;
    s_savedWinH = 0;
  }
}

static void saveSettings() {
  std::string path = Platform::getStorageDir() + "/hl_settings.ini";
  FILE* f = fopen(path.c_str(), "w");
  if (!f) return;
  int curW = s_savedWinW, curH = s_savedWinH;
  if (s_window && !s_isFullscreen) {
    int w = 0, h = 0;
    SDL_GetWindowSize(s_window, &w, &h);
    if (w >= 240 && h >= 320) {
      curW = w;
      curH = h;
    }
  }
  fprintf(f, "[Video]\n");
  fprintf(f, "bezel_mode=%d\n", static_cast<int>(s_bezelMode));
  fprintf(f, "target_fps=%d\n", s_targetFps);
  fprintf(f, "aspect_mode=%d\n", static_cast<int>(s_aspectMode));
  fprintf(f, "fullscreen=%d\n", s_isFullscreen ? 1 : 0);
  if (curW > 0 && curH > 0) {
    fprintf(f, "window_w=%d\n", curW);
    fprintf(f, "window_h=%d\n", curH);
  }
  fprintf(f, "[Localization]\n");
  fprintf(f, "language=%s\n", s_currentLanguage.c_str());
  fclose(f);
}

static void loadBezelTextures() {
  if (!s_renderer) return;
  if (!s_texFontOsd) {
    s_texFontOsd = loadRgbaTexture("font_osd");
  }
  if (s_bezelMode == BEZEL_ZERO && !s_texBezelZero) {
    s_texBezelZero = loadRgbaTexture("bezel_zero");
    if (!s_texBezelZero) {
      s_texBezelZero = loadRgbaTexture("bezel_soltia");
    }
  } else if (s_bezelMode == BEZEL_SLATE && !s_texBezelSlate) {
    s_texBezelSlate = loadRgbaTexture("bezel_slate");
  }
}

static void drawOsd(int winW, int winH) {
  if (s_osdMessage.empty() || SDL_GetTicks() >= s_osdExpireTime || !s_renderer) return;

  uint32_t now = SDL_GetTicks();
  uint32_t timeLeft = s_osdExpireTime - now;
  Uint8 alpha = 255;
  if (timeLeft < 500) {
    alpha = static_cast<Uint8>((timeLeft * 255) / 500);
  }

  // Identifica resolução da textura de fonte (suporta dinamicamente 22x36 ou 44x72)
  int texW = 0, texH = 0;
  if (s_texFontOsd) {
    SDL_QueryTexture(s_texFontOsd, nullptr, nullptr, &texW, &texH);
  }
  int srcCellW = (texW > 0) ? (texW / 16) : 22;
  int srcCellH = (texH > 0) ? (texH / 6) : 36;
  float cellAspect = (float)srcCellW / (float)srcCellH; // ~0.611f

  bool isPortrait = (winH > winW);
  int minDim = std::min(winW, winH);

  // Escala responsiva baseada na menor dimensão da tela:
  // No Switch 720p: baseScale = 1.0f -> charH = 34px (+62% maior que os 21px anteriores)
  // No Celular 1080p: baseScale = 1.5f -> charH = 51px (+142% maior que os 21px anteriores)
  // No Celular 1440p: baseScale = 2.0f -> charH = 68px
  float baseScale = std::max(1.0f, (float)minDim / 720.0f);
  float targetCharH = std::round(34.0f * baseScale);
  float targetCharW = std::round(targetCharH * cellAspect);

  // 1. Divide a mensagem em linhas (por quebra explícita \n ou quebra automática de palavras)
  std::vector<std::string> rawLines;
  size_t startPos = 0;
  while (startPos < s_osdMessage.length()) {
    size_t nlPos = s_osdMessage.find('\n', startPos);
    if (nlPos == std::string::npos) {
      rawLines.push_back(s_osdMessage.substr(startPos));
      break;
    }
    rawLines.push_back(s_osdMessage.substr(startPos, nlPos - startPos));
    startPos = nlPos + 1;
  }
  if (rawLines.empty()) return;

  float maxTextW = (float)winW * 0.90f - 48.0f;
  int maxCharsPerLine = std::max(18, (int)(maxTextW / targetCharW));

  std::vector<std::string> lines;
  for (const auto& rline : rawLines) {
    if ((int)rline.length() <= maxCharsPerLine) {
      lines.push_back(rline);
    } else {
      // Quebra inteligente por palavras para manter a fonte sempre ampla e legível
      size_t lineStart = 0;
      while (lineStart < rline.length()) {
        if (rline.length() - lineStart <= (size_t)maxCharsPerLine) {
          lines.push_back(rline.substr(lineStart));
          break;
        }
        size_t splitAt = lineStart + maxCharsPerLine;
        size_t spacePos = rline.rfind(' ', splitAt);
        if (spacePos != std::string::npos && spacePos > lineStart) {
          lines.push_back(rline.substr(lineStart, spacePos - lineStart));
          lineStart = spacePos + 1;
        } else {
          lines.push_back(rline.substr(lineStart, maxCharsPerLine));
          lineStart += maxCharsPerLine;
        }
      }
    }
  }

  // Verifica o comprimento máximo entre as linhas geradas
  size_t maxLineLen = 0;
  for (const auto& l : lines) {
    if (l.length() > maxLineLen) maxLineLen = l.length();
  }

  float totalTextW = (float)maxLineLen * targetCharW;
  if (totalTextW > maxTextW && maxLineLen > 0) {
    targetCharW = maxTextW / (float)maxLineLen;
    targetCharH = targetCharW / cellAspect;
    if (targetCharH < 26.0f) targetCharH = 26.0f;
    if (targetCharW < 15.0f) targetCharW = 15.0f;
  }

  int charW = (int)targetCharW;
  int charH = (int)targetCharH;
  int lineSpacing = (int)(6.0f * baseScale);
  int textW = (int)maxLineLen * charW;
  int padX = (int)(22.0f * baseScale);
  int padY = (int)(12.0f * baseScale);
  int bannerW = textW + padX * 2;
  int bannerH = (int)lines.size() * charH + (int)(lines.size() - 1) * lineSpacing + padY * 2;
  int bannerX = (winW - bannerW) / 2;

  // Posição vertical: em modo retrato, fica seguro abaixo da barra de status/notch (6.5% de winH)
  // em modo paisagem fica a 4.5% de winH
  int bannerY = isPortrait ? std::max(56, (int)(winH * 0.065f)) : std::max(28, (int)(winH * 0.045f));

  SDL_SetRenderDrawBlendMode(s_renderer, SDL_BLENDMODE_BLEND);

  // Sombra suave do banner (offset proporcional)
  int shadowOffset = std::max(3, (int)(4.0f * baseScale));
  SDL_Rect shadowRect = { bannerX + shadowOffset, bannerY + shadowOffset, bannerW, bannerH };
  SDL_SetRenderDrawColor(s_renderer, 0, 0, 0, (Uint8)((alpha * 160) / 255));
  SDL_RenderFillRect(s_renderer, &shadowRect);

  // Fundo escuro do banner (Frosted Dark Glass)
  SDL_Rect bgRect = { bannerX, bannerY, bannerW, bannerH };
  SDL_SetRenderDrawColor(s_renderer, 14, 18, 26, (Uint8)((alpha * 235) / 255));
  SDL_RenderFillRect(s_renderer, &bgRect);

  // Borda brilhante em cyan neon (dupla se alta resolução)
  SDL_SetRenderDrawColor(s_renderer, 0, 210, 255, (Uint8)((alpha * 220) / 255));
  SDL_RenderDrawRect(s_renderer, &bgRect);
  if (baseScale >= 1.3f) {
    SDL_Rect innerBorder = { bannerX + 1, bannerY + 1, bannerW - 2, bannerH - 2 };
    SDL_SetRenderDrawColor(s_renderer, 0, 180, 230, (Uint8)((alpha * 160) / 255));
    SDL_RenderDrawRect(s_renderer, &innerBorder);
  }

  // Texto centralizado por linha
  if (s_texFontOsd) {
    SDL_SetTextureAlphaMod(s_texFontOsd, alpha);
    for (size_t lineIdx = 0; lineIdx < lines.size(); lineIdx++) {
      const std::string& line = lines[lineIdx];
      int lineTextW = (int)line.length() * charW;
      int lineStartX = bannerX + (bannerW - lineTextW) / 2;
      int lineY = bannerY + padY + (int)lineIdx * (charH + lineSpacing);
      for (size_t i = 0; i < line.length(); i++) {
        char c = line[i];
        if (c < 32 || c > 126) c = ' ';
        int idx = c - 32;
        int col = idx % 16;
        int row = idx / 16;
        SDL_Rect src = { col * srcCellW, row * srcCellH, srcCellW, srcCellH };
        SDL_Rect dst = { lineStartX + (int)i * charW, lineY, charW, charH };
        SDL_RenderCopy(s_renderer, s_texFontOsd, &src, &dst);
      }
    }
  }
}

static void loadGamepadTextures() {
  if (s_gamepadTexturesLoaded || !s_renderer) return;
  s_texDpadBase = loadRgbaTexture("dpad_base");
  s_texDpadArrowActive = loadRgbaTexture("dpad_arrow_active");
  s_texBtn5 = loadRgbaTexture("btn_5");
  s_texBtn1 = loadRgbaTexture("btn_1");
  s_texBtn3 = loadRgbaTexture("btn_3");
  s_texBtn7 = loadRgbaTexture("btn_7");
  s_texBtn9 = loadRgbaTexture("btn_9");
  s_texBtnMenu = loadRgbaTexture("btn_menu");
  s_texBtnMap = loadRgbaTexture("btn_map");
  s_texBtnBack = loadRgbaTexture("btn_back");
  if (!s_texBtnBack) s_texBtnBack = loadRgbaTexture("btn_rsk");
  s_texBtnRsk = s_texBtnBack;
  s_texBtnRskRound = loadRgbaTexture("btn_rsk_round");
  s_texBtnPrev = loadRgbaTexture("btn_prev");
  s_texBtnNext = loadRgbaTexture("btn_next");
  s_texBtnEyeOpen = loadRgbaTexture("btn_eye_open");
  s_texBtnEyeClosed = loadRgbaTexture("btn_eye_closed");
  s_texBtnRotate = loadRgbaTexture("btn_rotate");
  s_texBtnAspect = loadRgbaTexture("btn_aspect");
  s_texBtnFps = loadRgbaTexture("btn_fps");
  s_texBtnGlow = loadRgbaTexture("btn_glow");
  loadBezelTextures();
  s_gamepadTexturesLoaded = true;
}

struct TouchButtonDef {
  int key;
  int cx, cy;
  int r;
  int w, h;
  SDL_Texture* tex;
};

struct GamepadLayout {
  SDL_Rect gameRect;
  SDL_Rect controllerBgRect;
  bool isPortrait;
  int dpadX, dpadY, dpadR;
  std::vector<TouchButtonDef> buttons;
};

static bool isSwitchDocked() {
#ifdef __SWITCH__
  return (appletGetOperationMode() == AppletOperationMode_Console);
#else
  return false;
#endif
}

static GamepadLayout calculateLayout(int winW, int winH) {
  GamepadLayout layout;
  layout.isPortrait = (winH > winW);
  layout.dpadR = 0;

  // No Nintendo Switch em modo Dock (TV), não há controles de toque na TV:
  // Ocultamos todos os botões virtuais sem exceção (D-Pad, ações, MENU, MAPA, olho, rotação, etc.)
  if (isSwitchDocked()) {
    float scaleX = (float)winW / (float)g_screenWidth;
    float scaleY = (float)winH / (float)g_screenHeight;
    float scale = std::min(scaleX, scaleY);
    int gameW = (int)((float)g_screenWidth * scale);
    int gameH = (int)((float)g_screenHeight * scale);
    int gameX = (winW - gameW) / 2;
    int gameY = (winH - gameH) / 2;
    layout.gameRect = { gameX, gameY, gameW, gameH };
    layout.controllerBgRect = { 0, 0, 0, 0 };
    layout.dpadR = 0;
    return layout;
  }

  if (layout.isPortrait) {
    // Modo Retrato (Smartphone em pé / TATE)
    float scaleW = (float)winW / (float)g_screenWidth;
    float scaleH = (float)winH / (float)g_screenHeight;
    float scale = std::min(scaleW, scaleH);
    int gameW = (int)((float)g_screenWidth * scale);
    int gameH = (int)((float)g_screenHeight * scale);
    int gameX = (winW - gameW) / 2;

    // Subir a tela do jogo para o topo absoluto da tela (com margem sutil para notch/status bar)
    // Liberando a parte inferior para que os botões virtuais fiquem 100% fora da área do jogo
    int gameY = std::max(0, (int)(winH * 0.015f));
    layout.gameRect = { gameX, gameY, gameW, gameH };
    layout.controllerBgRect = { 0, 0, 0, 0 }; // Sem fundo opaco, overlay translúcido sobre o jogo!

    // Botão de Ocultar/Reexibir Controles Virtuais no canto inferior esquerdo
    int rToggle = (int)(winW * 0.050f);
    int toggleX = (int)(winW * 0.08f);
    int toggleY = winH - (int)(winW * 0.070f);
    int stepToggle = (int)(rToggle * 2.25f);
    (void)stepToggle;
    int curUtilX = toggleX;

    layout.buttons.push_back({ KEY_TOGGLE_TOUCH_UI, curUtilX, toggleY, rToggle, rToggle * 2, rToggle * 2,
                               s_touchOverlayEnabled ? s_texBtnEyeOpen : s_texBtnEyeClosed });

#ifdef __SWITCH__
    curUtilX += stepToggle;
    layout.buttons.push_back({ KEY_TOGGLE_ORIENTATION, curUtilX, toggleY, rToggle, rToggle * 2, rToggle * 2, s_texBtnRotate });
#endif

    if (s_touchOverlayEnabled) {
      // D-Pad posicionado na zona inferior esquerda
      layout.dpadX = (int)(winW * 0.22f);
      layout.dpadY = winH - (int)(winW * 0.31f);
      layout.dpadR = (int)(winW * 0.175f);

      // Disposição clássica ergonômica em arco mantida estritamente (5 no centro, 1 e 7 na coluna esquerda, 3 no topo, 9 no topo-direito, 0 na direita-baixo):
      int actX = (int)(winW * 0.74f);
      int actY = winH - (int)(winW * 0.31f);
      int r5 = (int)(winW * 0.11f);
      int rSub = (int)(r5 * 0.74f);

      // 5 - Atacar / Confirmar (Centro, grande)
      layout.buttons.push_back({ 53, actX, actY, r5, r5 * 2, r5 * 2, s_texBtn5 });
      // 1 - Skill 1 (Esquerda-cima)
      layout.buttons.push_back({ 49, actX - (int)(r5 * 1.95f), actY - (int)(r5 * 0.95f), rSub, rSub * 2, rSub * 2, s_texBtn1 });
      // 3 - Skill 2 (Topo)
      layout.buttons.push_back({ 51, actX - (int)(r5 * 0.20f), actY - (int)(r5 * 2.10f), rSub, rSub * 2, rSub * 2, s_texBtn3 });
      // 7 - Skill 3 (Esquerda-baixo, abaixo de 1)
      layout.buttons.push_back({ 55, actX - (int)(r5 * 1.85f), actY + (int)(r5 * 1.15f), rSub, rSub * 2, rSub * 2, s_texBtn7 });
      // 9 - Skill 4 (Direita-cima)
      layout.buttons.push_back({ 57, actX + (int)(r5 * 1.35f), actY - (int)(r5 * 1.65f), rSub, rSub * 2, rSub * 2, s_texBtn9 });
      // 0 - Item / Poção HP (Direita-baixo, abaixo de 9 e alinhado ao 7)
      layout.buttons.push_back({ 48, actX + (int)(r5 * 1.35f), actY + (int)(r5 * 1.15f), rSub, rSub * 2, rSub * 2, s_texBtnRskRound ? s_texBtnRskRound : s_texBtnRsk });

      // Botões de Sistema (MENU, MAPA e BACK) posicionados lado a lado harmoniosamente acima do D-Pad
      int pillW = (int)(winW * 0.175f);
      int pillH = (int)(pillW * (100.0f / 240.0f));
      int sysY = (layout.dpadY - layout.dpadR) - pillH / 2 - (int)(winW * 0.035f);
      int menuX = (int)(winW * 0.12f);
      int mapX = (int)(winW * 0.31f);
      int backX = (int)(winW * 0.50f);

      layout.buttons.push_back({ -6, menuX, sysY, 0, pillW, pillH, s_texBtnMenu });
      layout.buttons.push_back({ 42, mapX, sysY, 0, pillW, pillH, s_texBtnMap });
      layout.buttons.push_back({ -7, backX, sysY, 0, pillW, pillH, s_texBtnBack ? s_texBtnBack : s_texBtnRsk });

      // Alternância de Poção (< e >) perfeitamente centralizadas no eixo horizontal da tela
      int rArrow = (int)(winW * 0.055f);
      int arrowSpacing = (int)(rArrow * 1.25f);
      int potY = winH - (int)(winW * 0.070f);
      layout.buttons.push_back({ -101, winW / 2 - arrowSpacing, potY, rArrow, rArrow * 2, rArrow * 2, s_texBtnPrev });
      layout.buttons.push_back({ 35, winW / 2 + arrowSpacing, potY, rArrow, rArrow * 2, rArrow * 2, s_texBtnNext });
    }

  } else {
    // Modo Paisagem (Landscape)
    int gameH = winH;
    int gameW = (g_screenWidth == SCREEN_W_WIDESCREEN) ? (int)(gameH * (568.0f / 320.0f)) : (int)(gameH * (240.0f / 320.0f));
    if (gameW > winW) gameW = winW;
    int gameX = (winW - gameW) / 2;
    int gameY = (winH - gameH) / 2;
    layout.gameRect = { gameX, gameY, gameW, gameH };
    layout.controllerBgRect = { 0, 0, 0, 0 };

    int leftW = gameX;
    int rightX = gameX + gameW;
    int rightW = winW - rightX;

    int controlLeftW = (leftW >= (int)(winW * 0.20f)) ? leftW : (int)(winW * 0.26f);
    int controlRightW = (rightW >= (int)(winW * 0.20f)) ? rightW : (int)(winW * 0.26f);
    int controlRightX = winW - controlRightW;

    // Botao de Ocultar/Reexibir Controles Virtuais no canto inferior esquerdo
    int rToggleLand = (int)(winH * 0.055f);
    int toggleX = (int)(controlLeftW * 0.16f);
    int toggleY = winH - (int)(winH * 0.09f);
    int stepToggleLand = (int)(rToggleLand * 2.25f);
    (void)stepToggleLand;
    int curUtilXLand = toggleX;

    layout.buttons.push_back({ KEY_TOGGLE_TOUCH_UI, curUtilXLand, toggleY, rToggleLand, rToggleLand * 2, rToggleLand * 2,
                               s_touchOverlayEnabled ? s_texBtnEyeOpen : s_texBtnEyeClosed });

#ifdef __SWITCH__
    curUtilXLand += stepToggleLand;
    layout.buttons.push_back({ KEY_TOGGLE_ORIENTATION, curUtilXLand, toggleY, rToggleLand, rToggleLand * 2, rToggleLand * 2, s_texBtnRotate });
#endif

    if (s_touchOverlayEnabled) {
      // D-Pad na coluna esquerda (grande e confortavel)
      layout.dpadX = controlLeftW / 2;
      layout.dpadY = (int)(winH * 0.65f);
      layout.dpadR = std::min((int)(controlLeftW * 0.35f), (int)(winH * 0.25f));

      // MENU proporcional e grande no topo da coluna esquerda
      int menuW = std::min(240, (int)(controlLeftW * 0.48f));
      int menuH = (int)(menuW * (100.0f / 240.0f));
      layout.buttons.push_back({ -6, controlLeftW / 2, (int)(winH * 0.14f), 0, menuW, menuH, s_texBtnMenu });

      // Setas circulares para pocoes (< e >) na coluna ESQUERDA (entre MENU e D-Pad, super ergonomico)
      int rArrowLand = (int)(winH * 0.075f);
      int arrowSpacingLand = (int)(rArrowLand * 1.35f);
      layout.buttons.push_back({ -101, controlLeftW / 2 - arrowSpacingLand, (int)(winH * 0.33f), rArrowLand, rArrowLand * 2, rArrowLand * 2, s_texBtnPrev });
      layout.buttons.push_back({ 35, controlLeftW / 2 + arrowSpacingLand, (int)(winH * 0.33f), rArrowLand, rArrowLand * 2, rArrowLand * 2, s_texBtnNext });

      // MAPA e BACK (-7) no topo da coluna direita (grandes e legiveis)
      int topPillW = std::min(200, (int)(controlRightW * 0.38f));
      int topPillH = (int)(topPillW * (100.0f / 240.0f));
      layout.buttons.push_back({ 42, controlRightX + (int)(controlRightW * 0.28f), (int)(winH * 0.14f), 0, topPillW, topPillH, s_texBtnMap });
      layout.buttons.push_back({ -7, controlRightX + (int)(controlRightW * 0.72f), (int)(winH * 0.14f), 0, topPillW, topPillH, s_texBtnBack ? s_texBtnBack : s_texBtnRsk });

      // Botoes de acao no formato ergonomico favorito na coluna direita (amplo e espacoso sem as setas!)
      int actX = controlRightX + (int)(controlRightW * 0.50f);
      int actY = (int)(winH * 0.65f);
      int r5 = std::min((int)(controlRightW * 0.17f), (int)(winH * 0.13f));
      int rSub = (int)(r5 * 0.74f);

      layout.buttons.push_back({ 53, actX, actY, r5, r5 * 2, r5 * 2, s_texBtn5 });
      layout.buttons.push_back({ 49, actX - (int)(r5 * 1.95f), actY - (int)(r5 * 0.95f), rSub, rSub * 2, rSub * 2, s_texBtn1 });
      layout.buttons.push_back({ 51, actX - (int)(r5 * 0.20f), actY - (int)(r5 * 2.10f), rSub, rSub * 2, rSub * 2, s_texBtn3 });
      layout.buttons.push_back({ 55, actX - (int)(r5 * 1.85f), actY + (int)(r5 * 1.15f), rSub, rSub * 2, rSub * 2, s_texBtn7 });
      layout.buttons.push_back({ 57, actX + (int)(r5 * 1.35f), actY - (int)(r5 * 1.65f), rSub, rSub * 2, rSub * 2, s_texBtn9 });
      layout.buttons.push_back({ 48, actX + (int)(r5 * 1.35f), actY + (int)(r5 * 1.15f), rSub, rSub * 2, rSub * 2, s_texBtnRskRound ? s_texBtnRskRound : s_texBtnRsk });
    }
  }

  return layout;
}

static int hitTestTouch(float touchX, float touchY, const GamepadLayout& layout) {
  // 1. Testa D-Pad primeiro se o toque estiver na sua vizinhança e D-Pad estiver ativo
  if (layout.dpadR > 0) {
    float ddx = touchX - layout.dpadX;
    float ddy = touchY - layout.dpadY;
    float distDpad = sqrt(ddx * ddx + ddy * ddy);
    if (distDpad <= layout.dpadR * 1.25f && distDpad >= layout.dpadR * 0.08f) {
      if (std::abs(ddx) > std::abs(ddy)) {
        return (ddx < 0) ? -3 : -4; // Left / Right
      } else {
        return (ddy < 0) ? -1 : -2; // Up / Down
      }
    }
  }

  // 2. Para os botões: seleciona o botão com menor proporção de distância (o mais próximo exato do dedo)
  int bestKey = 0;
  float bestDistRatio = 1.0f;

  for (const auto& b : layout.buttons) {
    if (b.r > 0) {
      float bx = touchX - b.cx;
      float by = touchY - b.cy;
      float d = sqrt(bx * bx + by * by);
      float maxR = b.r * 1.30f;
      if (d <= maxR) {
        float ratio = d / maxR;
        if (ratio < bestDistRatio) {
          bestDistRatio = ratio;
          bestKey = b.key;
        }
      }
    } else {
      float dx = std::abs(touchX - b.cx);
      float dy = std::abs(touchY - b.cy);
      float maxW = b.w * 0.70f;
      float maxH = b.h * 0.70f;
      if (dx <= maxW && dy <= maxH) {
        float ratio = std::max(dx / maxW, dy / maxH);
        if (ratio < bestDistRatio) {
          bestDistRatio = ratio;
          bestKey = b.key;
        }
      }
    }
  }

  return bestKey;
}

static void drawGamepad(const GamepadLayout& layout) {
  if (!s_renderer || isSwitchDocked()) return;

  // 1. D-Pad Virtual (Translúcido / Frosted Glass Overlay) se controles habilitados
  if (s_touchOverlayEnabled && s_texDpadBase && layout.dpadR > 0) {
    bool dpadActive = (s_touchHeldDirection != 0);
    SDL_SetTextureAlphaMod(s_texDpadBase, dpadActive ? 230 : 155);

    SDL_Rect dstDpad = {
      layout.dpadX - layout.dpadR,
      layout.dpadY - layout.dpadR,
      layout.dpadR * 2,
      layout.dpadR * 2
    };
    SDL_RenderCopy(s_renderer, s_texDpadBase, nullptr, &dstDpad);

    // Seta direcional ativa iluminada em cyan neon
    if (dpadActive && s_texDpadArrowActive) {
      SDL_SetTextureAlphaMod(s_texDpadArrowActive, 255);
      int arrDist = (int)(layout.dpadR * 0.58f);
      int arrSz = (int)(layout.dpadR * 0.40f);
      double angle = 0;
      int ax = layout.dpadX, ay = layout.dpadY;
      if (s_touchHeldDirection == -1) { ay -= arrDist; angle = 0; }
      else if (s_touchHeldDirection == -2) { ay += arrDist; angle = 180; }
      else if (s_touchHeldDirection == -3) { ax -= arrDist; angle = 270; }
      else if (s_touchHeldDirection == -4) { ax += arrDist; angle = 90; }

      SDL_Rect dstArr = { ax - arrSz / 2, ay - arrSz / 2, arrSz, arrSz };
      SDL_RenderCopyEx(s_renderer, s_texDpadArrowActive, nullptr, &dstArr, angle, nullptr, SDL_FLIP_NONE);
    }
  }

  // 2. Botões de Ação e Sistema (Translúcidos em repouso, iluminados ao toque)
  for (const auto& b : layout.buttons) {
    if (!b.tex) continue;
    bool isHeld = isTouchKeyHeld(b.key);
    
    if (b.key == KEY_TOGGLE_TOUCH_UI || b.key == KEY_TOGGLE_ORIENTATION ||
        b.key == KEY_TOGGLE_TOUCH_ASPECT || b.key == KEY_TOGGLE_TOUCH_FPS) {
      Uint8 alpha = isHeld ? 255 : (s_touchOverlayEnabled ? 150 : 110);
      SDL_SetTextureAlphaMod(b.tex, alpha);
    } else {
      SDL_SetTextureAlphaMod(b.tex, isHeld ? 255 : 155);
    }

    SDL_Rect dst = { b.cx - b.w / 2, b.cy - b.h / 2, b.w, b.h };
    SDL_RenderCopy(s_renderer, b.tex, nullptr, &dst);

    // Halo / Brilho Neon Cyan quando o botão é pressionado
    if (isHeld && s_texBtnGlow) {
      SDL_SetTextureAlphaMod(s_texBtnGlow, 220);
      int glowSz = (int)(std::max(b.w, b.h) * 1.35f);
      SDL_Rect dstGlow = { b.cx - glowSz / 2, b.cy - glowSz / 2, glowSz, glowSz };
      SDL_RenderCopy(s_renderer, s_texBtnGlow, nullptr, &dstGlow);
    }
  }
}

static int getHeldDirection() {
  if (s_touchHeldDirection != 0) return s_touchHeldDirection;
  const Uint8* k = SDL_GetKeyboardState(nullptr);
  if (k[SDL_SCANCODE_W] || k[SDL_SCANCODE_UP]) return -1;
  if (k[SDL_SCANCODE_S] || k[SDL_SCANCODE_DOWN]) return -2;
  if (k[SDL_SCANCODE_A] || k[SDL_SCANCODE_LEFT]) return -3;
  if (k[SDL_SCANCODE_D] || k[SDL_SCANCODE_RIGHT]) return -4;
  if (k[SDL_SCANCODE_KP_2]) return 50;
  if (k[SDL_SCANCODE_KP_8]) return 56;
  if (k[SDL_SCANCODE_KP_4]) return 52;
  if (k[SDL_SCANCODE_KP_6]) return 54;

  return getGamepadHeldDirection();
}

// Verifica se a tela de menu do jogo (ax / di.var_byte_d == 5) está ativa
static bool isMenuModeActive(VM& vm) {
  static VM* s_cachedVm = nullptr;
  static ClassInfo* s_diCls = nullptr;
  static FieldInfo* s_fD = nullptr;

  if (s_cachedVm != &vm || !s_diCls || !s_fD) {
    s_cachedVm = &vm;
    s_diCls = vm.findClass("di");
    s_fD = s_diCls ? vm.findField(s_diCls, "d:B") : nullptr;
  }
  if (!s_diCls || !s_fD || !s_fD->isStatic || s_fD->index < 0 || s_fD->index >= (int)s_diCls->statics.size()) {
    return false;
  }
  return s_diCls->statics[s_fD->index].i == 5;
}

// Detecta se há diálogo ou cutscene ativa
static bool isCutsceneActive(VM& vm) {
  ClassInfo* ebCls = vm.findClass("eb");
  if (ebCls) {
    FieldInfo* f = vm.findField(ebCls, "var_boolean_f:Z");
    if (!f) f = vm.findField(ebCls, "f:Z");
    if (f && f->isStatic && f->index >= 0 && f->index < (int)ebCls->statics.size()) {
      if (ebCls->statics[f->index].i != 0) return true;
    }
  }
  ClassInfo* gCls = vm.findClass("g");
  if (gCls) {
    FieldInfo* f = vm.findField(gCls, "var_boolean_f:Z");
    if (!f) f = vm.findField(gCls, "f:Z");
    if (f && f->isStatic && f->index >= 0 && f->index < (int)gCls->statics.size()) {
      if (gCls->statics[f->index].i != 0) return true;
    }
  }
  return false;
}

static void sendKeyPressed(VM& vm, int key) {
  if (!g_display || !g_display->current) return;
  // Se estiver no menu ingame (ax.class / di.d == 5), converte Ação ('5' = 53) para Confirmação (-6 / LSK)
  // permitindo selecionar e entrar na opção destacada pelo direcional com o botão 5 / Gamepad A
  if (key == 53 && isMenuModeActive(vm)) {
    key = -6;
  }
  vm.gilLock();
  ThreadCtx inputCtx;
  inputCtx.id = 0;
  ThreadCtx* oldTctx = tctx;
  if (!tctx) tctx = &inputCtx;
  try {
    Value args[1]; args[0].i = key; Value ret[2];
    vm.invokeVirtual(g_display->current, "keyPressed:(I)V", args, 1, ret);
  } catch (JavaThrow& jt) {
    boot_log("[Input Exception] Excecao Java em keyPressed(%d): %s\n", key, describeThrowable(vm, jt.ex).c_str());
  } catch (const std::exception& e) {
    boot_log("[Input Exception] std::exception em keyPressed(%d): %s\n", key, e.what());
  } catch (...) {
    boot_log("[Input Exception] Excecao desconhecida em keyPressed(%d)!\n", key);
  }
  if (tctx == &inputCtx) tctx = oldTctx;
  vm.gilUnlock();
}

static void sendKeyReleased(VM& vm, int key) {
  if (!g_display || !g_display->current) return;
  if (key == 53 && isMenuModeActive(vm)) {
    key = -6;
  }
  vm.gilLock();
  ThreadCtx inputCtx;
  inputCtx.id = 0;
  ThreadCtx* oldTctx = tctx;
  if (!tctx) tctx = &inputCtx;
  try {
    Value args[1]; args[0].i = key; Value ret[2];
    vm.invokeVirtual(g_display->current, "keyReleased:(I)V", args, 1, ret);
  } catch (JavaThrow& jt) {
    boot_log("[Input Exception] Excecao Java em keyReleased(%d): %s\n", key, describeThrowable(vm, jt.ex).c_str());
  } catch (const std::exception& e) {
    boot_log("[Input Exception] std::exception em keyReleased(%d): %s\n", key, e.what());
  } catch (...) {
    boot_log("[Input Exception] Excecao desconhecida em keyReleased(%d)!\n", key);
  }
  if (tctx == &inputCtx) tctx = oldTctx;
  vm.gilUnlock();
}

static void cyclePotionPrev(VM& vm) {
  sendKeyPressed(vm, 35);
  sendKeyReleased(vm, 35);
}

static void cyclePotionNext(VM& vm) {
  sendKeyPressed(vm, 35);
  sendKeyReleased(vm, 35);
}

static void getTouchCoords(const SDL_TouchFingerEvent& tf, int winW, int winH, float& outX, float& outY, int& outW, int& outH) {
#ifdef __SWITCH__
  if (s_screenRotation == 1) { // 90° CW
    outW = 720;
    outH = 1280;
    outX = tf.y * 720.0f;
    outY = (1.0f - tf.x) * 1280.0f;
    return;
  } else if (s_screenRotation == 2) { // 270° CCW / Flip Grip
    outW = 720;
    outH = 1280;
    outX = (1.0f - tf.y) * 720.0f;
    outY = tf.x * 1280.0f;
    return;
  }
#endif
  outW = winW;
  outH = winH;
  outX = tf.x * winW;
  outY = tf.y * winH;
}

static uint32_t s_modalClosedTime = 0;
static bool s_lastModalActiveState = false;

bool Platform::pollEvents(VM& vm) {
  s_lastVm = &vm;
  if (s_quit) return false;
#ifdef __SWITCH__
  if (!appletMainLoop()) {
    s_quit = true;
    return false;
  }
#endif
  int pendingW = s_pendingAspectWidth.exchange(-1);
  int targetW = (pendingW > 0) ? pendingW : determineTargetWidth(s_aspectMode);
  if (g_screenWidth != targetW || !s_screenTexture || pendingW > 0) {
    applyAspectWidth(targetW, &vm);
  }
  CloudSave::update(&vm);

  bool curModalActive = Updater::isPromptActive() || CloudSave::isModalActive();
  if (s_lastModalActiveState && !curModalActive) {
    s_modalClosedTime = SDL_GetTicks();
    s_activeFingers.clear();
  }
  s_lastModalActiveState = curModalActive;

  SDL_Event ev;
  while (SDL_PollEvent(&ev)) {
    // Se o diálogo modal do Updater estiver ativo, direciona os eventos com prioridade total
    if (Updater::isPromptActive()) {
      int key = 0;
      if (ev.type == SDL_KEYDOWN) {
        if (ev.key.keysym.sym == SDLK_RETURN || ev.key.keysym.sym == SDLK_KP_ENTER ||
            ev.key.keysym.sym == SDLK_SPACE || ev.key.keysym.sym == SDLK_5 || ev.key.keysym.sym == SDLK_KP_5) {
          key = 53; // Confirmar
        } else if (ev.key.keysym.sym == SDLK_ESCAPE || ev.key.keysym.sym == SDLK_BACKSPACE ||
                   ev.key.keysym.sym == SDLK_e) {
          key = -7; // Cancelar
        }
      } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
        int mkey = mapControllerButton(ev.cbutton.button);
        if (mkey == 53) {
          key = 53; // Confirmar (A no Switch, A no Xbox/PC)
        } else if (mkey == -7 || mkey == -8) {
          key = -7; // Cancelar (B no Switch, B no Xbox/PC)
        }
      } else if (ev.type == SDL_FINGERDOWN) {
        int renW = 0, renH = 0;
        SDL_GetRendererOutputSize(s_renderer, &renW, &renH);
        if (renW <= 0 || renH <= 0) SDL_GetWindowSize(s_window, &renW, &renH);
        float tx = 0, ty = 0;
        int tw = 0, th = 0;
        getTouchCoords(ev.tfinger, renW, renH, tx, ty, tw, th);
        Updater::handleClick((int)tx, (int)ty);
        continue;
      } else if (ev.type == SDL_MOUSEBUTTONDOWN) {
        if (ev.button.which != SDL_TOUCH_MOUSEID) {
          Updater::handleClick(ev.button.x, ev.button.y);
        }
        continue;
      }

      if (key != 0) {
        Updater::handleInput(key);
      }
      continue; // Bloqueia propagação para o motor de jogo enquanto o modal estiver aberto
    }

    // Se o diálogo modal do CloudSave estiver ativo, direciona os eventos com prioridade total
    if (CloudSave::isModalActive()) {
      int key = 0;
      if (ev.type == SDL_KEYDOWN) {
        if (ev.key.keysym.sym == SDLK_RETURN || ev.key.keysym.sym == SDLK_KP_ENTER ||
            ev.key.keysym.sym == SDLK_SPACE || ev.key.keysym.sym == SDLK_5 || ev.key.keysym.sym == SDLK_KP_5) {
          key = 53; // Confirmar
        } else if (ev.key.keysym.sym == SDLK_ESCAPE || ev.key.keysym.sym == SDLK_BACKSPACE ||
                   ev.key.keysym.sym == SDLK_e) {
          key = -7; // Cancelar
        } else if (ev.key.keysym.sym == SDLK_1 || ev.key.keysym.sym == SDLK_KP_1) {
          key = 49; // 1 (Backup)
        } else if (ev.key.keysym.sym == SDLK_2 || ev.key.keysym.sym == SDLK_KP_2) {
          key = 50; // 2 (Restaurar)
        } else if (ev.key.keysym.sym == SDLK_3 || ev.key.keysym.sym == SDLK_KP_3) {
          key = 51; // 3 (Desconectar)
        }
      } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
#if defined(__SWITCH__)
        if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_B) {
          key = 53; // Switch físico ( A ) -> Confirmar / Fazer Backup
        } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_A) {
          key = -7; // Switch físico ( B ) -> Cancelar / Fechar
        } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_Y) {
          key = 50; // Switch físico ( X ) -> Baixar da Nuvem / Restaurar
        } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_X) {
          key = 51; // Switch físico ( Y ) -> Desconectar
        }
#else
        if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_A) {
          key = 53; // Xbox/PC ( A ) -> Confirmar / Fazer Backup
        } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_B) {
          key = -7; // Xbox/PC ( B ) -> Cancelar / Fechar
        } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_X) {
          key = 50; // Xbox/PC ( X ) -> Baixar da Nuvem / Restaurar
        } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_Y) {
          key = 51; // Xbox/PC ( Y ) -> Desconectar
        }
#endif
      } else if (ev.type == SDL_FINGERDOWN) {
        int renW = 0, renH = 0;
        SDL_GetRendererOutputSize(s_renderer, &renW, &renH);
        if (renW <= 0 || renH <= 0) SDL_GetWindowSize(s_window, &renW, &renH);
        float tx = 0, ty = 0;
        int tw = 0, th = 0;
        getTouchCoords(ev.tfinger, renW, renH, tx, ty, tw, th);
        CloudSave::handleClick((int)tx, (int)ty, &vm);
        continue;
      } else if (ev.type == SDL_MOUSEBUTTONDOWN) {
        if (ev.button.which != SDL_TOUCH_MOUSEID) {
          CloudSave::handleClick(ev.button.x, ev.button.y, &vm);
        }
        continue;
      }

      if (key != 0) {
        CloudSave::handleInput(key, &vm);
      }
      continue; // Bloqueia propagação para o motor de jogo enquanto o modal estiver aberto
    }

    // Cooldown de segurança pós-fechamento de modal: previne que toques ou cliques residuais atinjam o menu de trás
    if (SDL_GetTicks() - s_modalClosedTime < 350) {
      if (ev.type == SDL_FINGERDOWN || ev.type == SDL_FINGERUP || ev.type == SDL_FINGERMOTION ||
          ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_MOUSEBUTTONUP || ev.type == SDL_MOUSEMOTION) {
        continue;
      }
    }

    if (ev.type == SDL_QUIT) {
      s_quit = true;
      return false;
    }

    else if (ev.type == SDL_WINDOWEVENT) {
      if (ev.window.event == SDL_WINDOWEVENT_RESIZED || ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
        if (!s_isFullscreen) {
          s_savedWinW = ev.window.data1;
          s_savedWinH = ev.window.data2;
          saveSettings();
        }
        int pendingW2 = s_pendingAspectWidth.exchange(-1);
        int targetW2 = (pendingW2 > 0) ? pendingW2 : determineTargetWidth(s_aspectMode);
        if (g_screenWidth != targetW2 || !s_screenTexture || pendingW2 > 0) {
          applyAspectWidth(targetW2, &vm);
        }
        bool needLock = !vm.isGilOwner();
        if (needLock) vm.gilLock();
        setVmStaticBool(vm, "g", "var_boolean_a", true);
        setVmStaticBool(vm, "g", "a", true);
        setVmStaticBool(vm, "bs", "c", true);
        setVmStaticBool(vm, "bs", "var_boolean_c", true);
        setVmStaticBool(vm, "rpg/a", "a", true);
        setVmStaticBool(vm, "rpg/a", "var_boolean_a", true);
        if (needLock) vm.gilUnlock();
      }
    }

    // Gerenciamento de conexão quente de Gamepads (Hotplug)
    if (ev.type == SDL_CONTROLLERDEVICEADDED) {
      int idx = ev.cdevice.which;
      if (SDL_IsGameController(idx)) {
        SDL_GameController* pad = SDL_GameControllerOpen(idx);
        if (pad) {
          s_controllers.push_back(pad);
          printf("[Gamepad] Controle conectado: %s (slot %d)\n", SDL_GameControllerName(pad), idx);
          SDL_GameControllerRumble(pad, 0x4000, 0x4000, 150);
        }
      }
    } else if (ev.type == SDL_CONTROLLERDEVICEREMOVED) {
      SDL_JoystickID jid = ev.cdevice.which;
      for (auto it = s_controllers.begin(); it != s_controllers.end(); ) {
        SDL_Joystick* j = SDL_GameControllerGetJoystick(*it);
        if (j && SDL_JoystickInstanceID(j) == jid) {
          printf("[Gamepad] Controle desconectado: %s\n", SDL_GameControllerName(*it));
          SDL_GameControllerClose(*it);
          it = s_controllers.erase(it);
        } else {
          ++it;
        }
      }
    }

    // Botões do Gamepad
    else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
      if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_BACK) {
        // SELECT segurado: inicia monitoramento de combo
        s_selectButtonHeld = true;
        s_selectUsedInCombo = false;
        continue;
      } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_START) {
        // Combo SELECT + START -> Alterna Proporção (3:4 Original <-> 16:9 True Widescreen)
        if (s_selectButtonHeld) {
          s_selectUsedInCombo = true;
          s_startUsedInCombo = true;
          Platform::toggleAspect(&vm);
          continue;
        }
        s_startUsedInCombo = false;
      } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSTICK) {
        // Combo SELECT + R3 -> Alterna Moldura (Bezel: Zero <-> Ardósia <-> Preto)
        // R3 isolado -> Alterna Velocidade (15 FPS Padrão <-> 30 FPS Turbo)
        if (s_selectButtonHeld) {
          s_selectUsedInCombo = true;
          Platform::toggleBezel();
        } else {
          Platform::toggleFps();
        }
        continue;
      } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE) {
        Platform::toggleAspect(&vm);
        continue;
      }
      int key = mapControllerButton(ev.cbutton.button);
      if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_START) {
        key = isMenuModeActive(vm) ? -7 : -6;
      }
      if (key != 0 && g_display && g_display->current) {
        if (isDirectionKey(key)) {
          if (s_activeDirection != key) {
            s_activeDirection = key;
            s_directionPressTime = SDL_GetTicks();
            s_directionLastRepeatTime = s_directionPressTime;
            sendKeyPressed(vm, key);
          }
        } else {
          sendKeyPressed(vm, key);
        }
      }
    } else if (ev.type == SDL_CONTROLLERBUTTONUP) {
      if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_BACK) {
        s_selectButtonHeld = false;
        // Se SELECT foi solto sem uso em combo, envia Pular Diálogo ('#') em cutscene ou Minimapa ('*') no jogo
        if (!s_selectUsedInCombo && g_display && g_display->current) {
          if (isCutsceneActive(vm)) {
            sendKeyPressed(vm, 35);
            sendKeyReleased(vm, 35);
          } else {
            sendKeyPressed(vm, 42);
            sendKeyReleased(vm, 42);
          }
        }
        continue;
      } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_START) {
        if (s_startUsedInCombo) {
          s_startUsedInCombo = false;
          continue;
        }
      } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSTICK) {
        continue;
      }
      int key = mapControllerButton(ev.cbutton.button);
      if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_START) {
        key = isMenuModeActive(vm) ? -7 : -6;
      }
      if (key != 0 && g_display && g_display->current) {
        if (isDirectionKey(key)) {
          int held = getHeldDirection();
          if (held != 0) {
            s_activeDirection = held;
            s_directionPressTime = SDL_GetTicks();
            s_directionLastRepeatTime = s_directionPressTime;
            sendKeyPressed(vm, held);
          } else {
            s_activeDirection = 0;
            sendKeyReleased(vm, key);
          }
        } else {
          sendKeyReleased(vm, key);
        }
      }
    }

    // Eixos Analógicos do Gamepad (Gatilhos L2/R2 e Analógico Esquerdo)
    else if (ev.type == SDL_CONTROLLERAXISMOTION) {
      if (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) {
        bool down = ev.caxis.value > 16000;
        if (down != s_ltHeld) {
          s_ltHeld = down;
          if (down) {
            cyclePotionNext(vm); // LT / L2 / ZL -> Poção MP / Pular Diálogo ('#' = 35)
          }
        }
      } else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
        bool down = ev.caxis.value > 16000;
        if (down != s_rtHeld) {
          s_rtHeld = down;
          if (down) {
            sendKeyPressed(vm, 48); // RT / R2 / ZR -> Poção HP ('0' = 48)
          } else {
            sendKeyReleased(vm, 48);
          }
        }
      } else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX || ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) {
        int held = getGamepadHeldDirection();
        if (held != s_activeDirection) {
          if (held != 0) {
            s_activeDirection = held;
            s_directionPressTime = SDL_GetTicks();
            s_directionLastRepeatTime = s_directionPressTime;
            sendKeyPressed(vm, held);
          } else if (s_activeDirection != 0 && getHeldDirection() == 0) {
            int oldKey = s_activeDirection;
            s_activeDirection = 0;
            sendKeyReleased(vm, oldKey);
          }
        }
      }
    }

    // Teclado
    else if (ev.type == SDL_KEYDOWN) {
      if (ev.key.keysym.sym == SDLK_F2) {
        if (!ev.key.repeat) Platform::nextLanguage(&vm);
        continue;
      } else if (ev.key.keysym.sym == SDLK_F4) {
        if (!ev.key.repeat) Platform::openCloudSave(&vm);
        continue;
      } else if (ev.key.keysym.sym == SDLK_F5) {
        if (!ev.key.repeat) Platform::toggleBezel();
        continue;
      } else if (ev.key.keysym.sym == SDLK_F6 || ev.key.keysym.sym == SDLK_F8) {
        if (!ev.key.repeat) Platform::toggleFps();
        continue;
      } else if (ev.key.keysym.sym == SDLK_F7 || ev.key.keysym.sym == SDLK_F10) {
        if (!ev.key.repeat) Platform::toggleAspect(&vm);
        continue;
      } else if (ev.key.keysym.sym == SDLK_F9) {
        if (!ev.key.repeat) Platform::checkForUpdates();
        continue;
      } else if (ev.key.keysym.sym == SDLK_F11 ||
                 (ev.key.keysym.sym == SDLK_RETURN && (ev.key.keysym.mod & KMOD_ALT))) {
        if (!ev.key.repeat) Platform::toggleFullscreen();
        continue;
      }
      int key = mapKey(ev.key.keysym.sym);
      if (key == -101) {
        if (!ev.key.repeat) {
          cyclePotionPrev(vm);
        }
      } else if (key != 0 && g_display && g_display->current) {
        if (isDirectionKey(key)) {
          if (!ev.key.repeat || s_activeDirection != key) {
            s_activeDirection = key;
            s_directionPressTime = SDL_GetTicks();
            s_directionLastRepeatTime = s_directionPressTime;
            sendKeyPressed(vm, key);
          }
        } else if (!ev.key.repeat) {
          sendKeyPressed(vm, key);
        }
      }
    } else if (ev.type == SDL_KEYUP) {
      int key = mapKey(ev.key.keysym.sym);
      if (key != 0 && g_display && g_display->current) {
        if (isDirectionKey(key)) {
          int held = getHeldDirection();
          if (held != 0) {
            s_activeDirection = held;
            s_directionPressTime = SDL_GetTicks();
            s_directionLastRepeatTime = s_directionPressTime;
            sendKeyPressed(vm, held);
          } else {
            s_activeDirection = 0;
            sendKeyReleased(vm, key);
          }
        } else {
          sendKeyReleased(vm, key);
        }
      }
    }

#if !defined(__ANDROID__) && !defined(__SWITCH__) && !defined(HL_IOS)
    // Cliques e Roda do Mouse no PC Desktop (ignora toques sintetizados de touchscreen)
    else if (ev.type == SDL_MOUSEBUTTONDOWN) {
      if (ev.button.which != SDL_TOUCH_MOUSEID && g_display && g_display->current) {
        if (ev.button.button == SDL_BUTTON_LEFT) {
          int winW = 0, winH = 0;
          SDL_GetWindowSize(s_window, &winW, &winH);
          GamepadLayout layout = calculateLayout(winW, winH);
          SDL_Rect gameDst = layout.gameRect;
          if (gameDst.w <= 0 || gameDst.h <= 0) {
            float scaleX = (float)winW / (float)g_screenWidth;
            float scaleY = (float)winH / (float)g_screenHeight;
            float scale = std::min(scaleX, scaleY);
            int dstW = (int)((float)g_screenWidth * scale);
            int dstH = (int)((float)g_screenHeight * scale);
            gameDst = { (winW - dstW) / 2, (winH - dstH) / 2, dstW, dstH };
          }
          int gameX = (gameDst.w > 0) ? (int)((ev.button.x - gameDst.x) * (float)g_screenWidth / (float)gameDst.w) : 0;
          int gameY = (gameDst.h > 0) ? (int)((ev.button.y - gameDst.y) * (float)g_screenHeight / (float)gameDst.h) : 0;

          if (!bd_handle_mouse_click(vm, gameX, gameY)) {
            sendKeyPressed(vm, 53); // Ação / Atacar / Confirmar
          }
        }
        else if (ev.button.button == SDL_BUTTON_RIGHT) sendKeyPressed(vm, -7); // Cancelar / Voltar / RSK
      }
    }
    else if (ev.type == SDL_MOUSEBUTTONUP) {
      if (ev.button.which != SDL_TOUCH_MOUSEID && g_display && g_display->current) {
        if (ev.button.button == SDL_BUTTON_LEFT) sendKeyReleased(vm, 53);
        else if (ev.button.button == SDL_BUTTON_RIGHT) sendKeyReleased(vm, -7);
      }
    }
    else if (ev.type == SDL_MOUSEWHEEL) {
      if (ev.wheel.y > 0) {
        cyclePotionPrev(vm); // Rolar para cima -> Poção anterior (Esquerda)
      } else if (ev.wheel.y < 0) {
        cyclePotionNext(vm); // Rolar para baixo -> Próxima poção (Direita) / Pular Diálogo
      }
    }
#endif

    // Toques na tela (Touchscreen Mobile / Virtual Controller)
    else if (ev.type == SDL_FINGERDOWN) {
      int winW = 0, winH = 0;
      SDL_GetRendererOutputSize(s_renderer, &winW, &winH);
      if (winW <= 0 || winH <= 0) SDL_GetWindowSize(s_window, &winW, &winH);
      float touchX = 0, touchY = 0;
      int layoutW = 0, layoutH = 0;
      getTouchCoords(ev.tfinger, winW, winH, touchX, touchY, layoutW, layoutH);
      GamepadLayout layout = calculateLayout(layoutW, layoutH);

      int key = hitTestTouch(touchX, touchY, layout);
      if ((key == 0 || !s_touchOverlayEnabled) && layout.gameRect.w > 0 && layout.gameRect.h > 0) {
        int gX = (int)((touchX - layout.gameRect.x) * (float)g_screenWidth / (float)layout.gameRect.w);
        int gY = (int)((touchY - layout.gameRect.y) * (float)g_screenHeight / (float)layout.gameRect.h);
        if (bd_handle_mouse_click(vm, gX, gY)) {
          Platform::rumble(0.15f, 30);
          continue;
        }
      }
      if (key == KEY_TOGGLE_TOUCH_UI) {
        s_touchOverlayEnabled = !s_touchOverlayEnabled;
        if (!s_touchOverlayEnabled) {
          // Solta direcional ou teclas mantidas para não travar andando
          if (s_activeDirection != 0 && g_display && g_display->current) {
            sendKeyReleased(vm, s_activeDirection);
          }
          s_activeDirection = 0;
          s_touchHeldDirection = 0;
          s_activeFingers.clear();
        }
        Platform::rumble(0.20f, 40);
      } else if (key == KEY_TOGGLE_ORIENTATION) {
        s_screenRotation = (s_screenRotation + 1) % 3;
        Platform::rumble(0.25f, 50);
        const char* rotNames[] = {
          "Orientacao: Paisagem Normal (1280x720)",
          "Orientacao: Retrato Vertical (TATE 90)",
          "Orientacao: Retrato Invertido (Flip Grip 270)"
        };
        Platform::showOsdMessage(rotNames[s_screenRotation]);
        if (s_aspectMode == ASPECT_AUTO) {
          int targetW = determineTargetWidth(ASPECT_AUTO);
          if (g_screenWidth != targetW) {
            applyAspectWidth(targetW, &vm);
          }
        }
      } else if (key == KEY_TOGGLE_TOUCH_ASPECT) {
        Platform::toggleAspect(&vm);
        Platform::rumble(0.20f, 40);
      } else if (key == KEY_TOGGLE_TOUCH_FPS) {
        Platform::toggleFps();
        Platform::rumble(0.20f, 40);
      } else if (key != 0 && s_touchOverlayEnabled) {
        if (key == -6 && isMenuModeActive(vm)) key = -7;
        s_activeFingers.push_back({ev.tfinger.fingerId, key});
        if (key == -101) {
          cyclePotionPrev(vm);
        } else if (key == 35) {
          cyclePotionNext(vm);
        } else if (isDirectionKey(key)) {
          s_touchHeldDirection = key;
          if (s_activeDirection != key) {
            s_activeDirection = key;
            s_directionPressTime = SDL_GetTicks();
            s_directionLastRepeatTime = s_directionPressTime;
            sendKeyPressed(vm, key);
          }
        } else {
          sendKeyPressed(vm, key);
        }
      }
    } else if (ev.type == SDL_FINGERMOTION) {
      int winW = 0, winH = 0;
      SDL_GetRendererOutputSize(s_renderer, &winW, &winH);
      if (winW <= 0 || winH <= 0) SDL_GetWindowSize(s_window, &winW, &winH);
      float touchX = 0, touchY = 0;
      int layoutW = 0, layoutH = 0;
      getTouchCoords(ev.tfinger, winW, winH, touchX, touchY, layoutW, layoutH);
      GamepadLayout layout = calculateLayout(layoutW, layoutH);

      for (auto& f : s_activeFingers) {
        if (f.id == ev.tfinger.fingerId) {
          int newKey = hitTestTouch(touchX, touchY, layout);
          if (newKey == KEY_TOGGLE_TOUCH_UI || newKey == KEY_TOGGLE_ORIENTATION ||
              newKey == KEY_TOGGLE_TOUCH_ASPECT || newKey == KEY_TOGGLE_TOUCH_FPS) newKey = 0;
          if (newKey == -6 && isMenuModeActive(vm)) newKey = -7;
          if (newKey != f.key) {
            int oldKey = f.key;
            f.key = newKey;
            if (isDirectionKey(oldKey)) {
              if (isDirectionKey(newKey)) {
                s_touchHeldDirection = newKey;
                s_activeDirection = newKey;
                s_directionPressTime = SDL_GetTicks();
                s_directionLastRepeatTime = s_directionPressTime;
                sendKeyPressed(vm, newKey);
              } else {
                s_touchHeldDirection = 0;
                sendKeyReleased(vm, oldKey);
              }
            } else if (oldKey != 0 && oldKey != -101 && oldKey != 35) {
              sendKeyReleased(vm, oldKey);
            }

            if (newKey != 0 && !isDirectionKey(newKey) && newKey != -101 && newKey != 35) {
              sendKeyPressed(vm, newKey);
            }
          }
          break;
        }
      }
    } else if (ev.type == SDL_FINGERUP) {
      for (auto it = s_activeFingers.begin(); it != s_activeFingers.end(); ) {
        if (it->id == ev.tfinger.fingerId) {
          int key = it->key;
          it = s_activeFingers.erase(it);
          if (isDirectionKey(key)) {
            int otherDir = 0;
            for (const auto& af : s_activeFingers) {
              if (isDirectionKey(af.key)) { otherDir = af.key; break; }
            }
            s_touchHeldDirection = otherDir;
            if (otherDir == 0) {
              s_activeDirection = 0;
              sendKeyReleased(vm, key);
            }
          } else if (key != 0 && key != -101 && key != 35) {
            sendKeyReleased(vm, key);
          }
        } else {
          ++it;
        }
      }
    }
  }

  // Movimentação contínua fluida: enquanto uma direção for mantida pressionada (seja por teclado ou gamepad),
  // alimenta o loop do jogo com repetições suaves no ritmo exato da taxa de passos
  if (s_activeDirection != 0 && g_display && g_display->current) {
    int held = getHeldDirection();
    if (held == 0) {
      int oldKey = s_activeDirection;
      s_activeDirection = 0;
      sendKeyReleased(vm, oldKey);
    } else {
      if (held != s_activeDirection) {
        s_activeDirection = held;
        s_directionPressTime = SDL_GetTicks();
        s_directionLastRepeatTime = s_directionPressTime;
        sendKeyPressed(vm, held);
      } else {
        uint32_t now = SDL_GetTicks();
        const uint32_t INITIAL_DELAY_MS = 160;
        const uint32_t REPEAT_INTERVAL_MS = 40;
        if (now - s_directionPressTime >= INITIAL_DELAY_MS && now - s_directionLastRepeatTime >= REPEAT_INTERVAL_MS) {
          s_directionLastRepeatTime = now;
          sendKeyPressed(vm, s_activeDirection);
        }
      }
    }
  }

  return !s_quit;
}

static void applyAspectWidth(int newWidth, VM* pVm) {
  if (s_mainThreadId != 0 && (unsigned long)SDL_ThreadID() != s_mainThreadId) {
    s_pendingAspectWidth = newWidth;
    return;
  }
  if (g_screenWidth == newWidth && s_screenTexture) {
    if (pVm) {
      bool needLock = !pVm->isGilOwner();
      if (needLock) pVm->gilLock();
      updateJavaViewportVariables(*pVm);
      forceRepaintImmediate(*pVm);
      if (needLock) pVm->gilUnlock();
    }
    return;
  }

  g_screenWidth = newWidth;
  g_screenHeight = SCREEN_HEIGHT;

  if (s_renderer) {
    if (s_screenTexture) SDL_DestroyTexture(s_screenTexture);
    s_screenTexture = SDL_CreateTexture(
        s_renderer,
        SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING,
        g_screenWidth, g_screenHeight);
    if (s_screenTexture) {
      SDL_SetTextureBlendMode(s_screenTexture, SDL_BLENDMODE_NONE);
    }
  }

  if (pVm) {
    bool needLock = !pVm->isGilOwner();
    if (needLock) pVm->gilLock();
    updateJavaViewportVariables(*pVm);
    forceRepaintImmediate(*pVm);
    if (needLock) pVm->gilUnlock();
  }
}

void Platform::present() {
  if (!s_renderer) return;

  int pendingW = s_pendingAspectWidth.exchange(-1);
  int targetW = (pendingW > 0) ? pendingW : determineTargetWidth(s_aspectMode);
  if (g_screenWidth != targetW || !s_screenTexture || pendingW > 0) {
    applyAspectWidth(targetW, s_lastVm);
  }

  if (!s_screenTexture) return;

  // Preenchimento contínuo e sem emendas das lacunas do HUD inferior em True Widescreen (16:9)
  if (g_screenWidth > 360) {
    int barH = 33;
    int barY = g_screenHeight - barH;
    int n4 = (g_screenWidth - 120) >> 1;
    int srcTileX = n4 - 60; // 164 em 568px

    // Verifica se os componentes do HUD inferior estão renderizados na tela
    uint32_t sampleTile = g_screenBuffer[(barY + 2) * g_screenWidth + srcTileX + 15];
    uint32_t sampleMid  = g_screenBuffer[(barY + 16) * g_screenWidth + srcTileX + 30];
    bool inMenu = (s_lastVm && isMenuModeActive(*s_lastVm));

    if (!inMenu && ((sampleTile & 0x00FFFFFF) != 0 || (sampleMid & 0x00FFFFFF) != 0)) {
      int leftEnd = 60;
      int midRightEnd = n4 + 180;
      int farRightStart = g_screenWidth - 60;

      for (int y = 0; y < barH; y++) {
        uint32_t* row = g_screenBuffer + (barY + y) * g_screenWidth;
        const uint32_t* srcTile = row + srcTileX;

        // 1. Preenche a lacuna esquerda (de 60 até n4 - 60 = 164)
        for (int i = 0; i < 60 && (60 + i) < srcTileX; i++) {
          row[60 + i] = srcTile[i];
        }
        int meetLeft = srcTileX - 60;
        if (meetLeft > leftEnd) {
          for (int i = 0; i < 60 && (meetLeft + i) < srcTileX; i++) {
            row[meetLeft + i] = srcTile[i];
          }
        }

        // 2. Preenche a lacuna direita (de n4 + 180 = 404 até g_screenWidth - 60 = 508)
        for (int i = 0; i < 60 && (midRightEnd + i) < farRightStart; i++) {
          row[midRightEnd + i] = srcTile[i];
        }
        int meetRight = farRightStart - 60;
        if (meetRight > midRightEnd) {
          for (int i = 0; i < 60 && (meetRight + i) < farRightStart; i++) {
            row[meetRight + i] = srcTile[i];
          }
        }
      }
    }
  }

  void* pixels = nullptr;
  int pitch = 0;
  if (SDL_LockTexture(s_screenTexture, nullptr, &pixels, &pitch) == 0) {
    for (int y = 0; y < g_screenHeight; y++) {
      memcpy((uint8_t*)pixels + y * pitch, g_screenBuffer + y * g_screenWidth, g_screenWidth * sizeof(uint32_t));
    }
    SDL_UnlockTexture(s_screenTexture);
  } else {
    SDL_UpdateTexture(s_screenTexture, nullptr, g_screenBuffer, g_screenWidth * sizeof(uint32_t));
  }

  int winW = 0, winH = 0;
  SDL_GetRendererOutputSize(s_renderer, &winW, &winH);
  if (winW <= 0 || winH <= 0) {
    SDL_GetWindowSize(s_window, &winW, &winH);
  }

  loadGamepadTextures();

  static bool s_wasSwitchDocked = false;
  static bool s_dockStateInit = false;
  bool currentDocked = isSwitchDocked();
  if (!s_dockStateInit) {
    s_wasSwitchDocked = currentDocked;
    s_dockStateInit = true;
  } else if (currentDocked != s_wasSwitchDocked) {
    s_wasSwitchDocked = currentDocked;
    Platform::showOsdMessage(currentDocked ? "Nintendo Switch (Modo TV / Dock Conectado)"
                                           : "Nintendo Switch (Modo Portatil / Handheld)");
  }

#ifdef __SWITCH__
  if (s_screenRotation != 0 && !currentDocked) {
    if (!s_rotateTarget) {
      s_rotateTarget = SDL_CreateTexture(
          s_renderer,
          SDL_PIXELFORMAT_RGBA8888,
          SDL_TEXTUREACCESS_TARGET,
          720, 1280);
    }
    if (s_rotateTarget) {
      SDL_SetRenderTarget(s_renderer, s_rotateTarget);
      SDL_SetRenderDrawColor(s_renderer, 10, 12, 16, 255);
      SDL_RenderClear(s_renderer);

      GamepadLayout layout = calculateLayout(720, 1280);
      SDL_RenderCopy(s_renderer, s_screenTexture, nullptr, &layout.gameRect);
      drawGamepad(layout);
      drawOsd(720, 1280);

      // Renderiza diálogos modais diretamente na textura portrait do Switch
      if (Updater::isPromptActive()) {
        Updater::drawModal(s_renderer, 720, 1280);
      }
      if (CloudSave::isModalActive()) {
        CloudSave::drawModal(s_renderer, 720, 1280);
      }

      SDL_SetRenderTarget(s_renderer, nullptr);
      SDL_SetRenderDrawColor(s_renderer, 0, 0, 0, 255);
      SDL_RenderClear(s_renderer);

      double angle = (s_screenRotation == 1) ? 90.0 : 270.0;
      SDL_Rect dstRect = { 280, -280, 720, 1280 };
      SDL_RenderCopyEx(s_renderer, s_rotateTarget, nullptr, &dstRect, angle, nullptr, SDL_FLIP_NONE);
      SDL_RenderPresent(s_renderer);
      return;
    }
  }
#endif

  SDL_SetRenderDrawColor(s_renderer, 0, 0, 0, 255);
  SDL_RenderClear(s_renderer);

  // Calcula geometria da tela de jogo com escala perfeitamente quadrada (pixel-perfect) sem distorção
  float scaleX = (float)winW / (float)g_screenWidth;
  float scaleY = (float)winH / (float)g_screenHeight;
  float scale = std::min(scaleX, scaleY);
  int dstW = (int)((float)g_screenWidth * scale);
  int dstH = (int)((float)g_screenHeight * scale);
  SDL_Rect dstGame = { (winW - dstW) / 2, (winH - dstH) / 2, dstW, dstH };

  GamepadLayout layout = calculateLayout(winW, winH);
#if defined(__ANDROID__) || defined(HL_IOS)
  if (layout.isPortrait) {
    dstGame = layout.gameRect;
  }
#elif defined(__SWITCH__)
  if (layout.isPortrait && s_touchOverlayEnabled && !currentDocked) {
    dstGame = layout.gameRect;
  }
#else
  if (s_touchOverlayEnabled && layout.isPortrait) {
    dstGame = layout.gameRect;
  }
#endif

  // Renderiza moldura temática nas laterais (pillarbox) se houver espaço
  if (g_screenWidth == SCREEN_W_ORIGINAL && dstGame.x > 0) {
    SDL_Texture* activeBezel = nullptr;
    if (s_bezelMode == BEZEL_ZERO) activeBezel = s_texBezelZero;
    else if (s_bezelMode == BEZEL_SLATE) activeBezel = s_texBezelSlate;

    if (activeBezel) {
      // Textura base de 1920x1080: coluna esquerda = [0..555], coluna direita = [1365..1920]
      SDL_Rect srcLeft = { 0, 0, 555, 1080 };
      SDL_Rect dstLeft = { 0, 0, dstGame.x, winH };
      SDL_RenderCopy(s_renderer, activeBezel, &srcLeft, &dstLeft);

      SDL_Rect srcRight = { 1365, 0, 555, 1080 };
      SDL_Rect dstRight = { dstGame.x + dstGame.w, 0, winW - (dstGame.x + dstGame.w), winH };
      SDL_RenderCopy(s_renderer, activeBezel, &srcRight, &dstRight);
    }
  }

  // Renderiza o buffer do jogo J2ME 240x320
  SDL_RenderCopy(s_renderer, s_screenTexture, nullptr, &dstGame);

#if defined(__ANDROID__) || defined(__SWITCH__) || defined(HL_IOS)
  {
    drawGamepad(layout);
  }
#else
  if (s_touchOverlayEnabled) {
    drawGamepad(layout);
  }
#endif

  // Desenha banner de notificação OSD
  drawOsd(winW, winH);

  // Renderiza diálogo modal do atualizador OTA se estiver ativo
  if (Updater::isPromptActive()) {
    Updater::drawModal(s_renderer, winW, winH);
  }

  // Renderiza diálogo modal do Cloud Save se estiver ativo
  if (CloudSave::isModalActive()) {
    CloudSave::drawModal(s_renderer, winW, winH);
  }

  SDL_RenderPresent(s_renderer);
}

void Platform::shutdown() {
  CloudSave::shutdown();
  Updater::shutdown();
  MidiSynth::shutdown();
  for (auto* pad : s_controllers) {
    if (pad) SDL_GameControllerClose(pad);
  }
  s_controllers.clear();
  if (s_rotateTarget) { SDL_DestroyTexture(s_rotateTarget); s_rotateTarget = nullptr; }
  if (s_texDpadBase) { SDL_DestroyTexture(s_texDpadBase); s_texDpadBase = nullptr; }
  if (s_texDpadArrowActive) { SDL_DestroyTexture(s_texDpadArrowActive); s_texDpadArrowActive = nullptr; }
  if (s_texBtn5) { SDL_DestroyTexture(s_texBtn5); s_texBtn5 = nullptr; }
  if (s_texBtn1) { SDL_DestroyTexture(s_texBtn1); s_texBtn1 = nullptr; }
  if (s_texBtn3) { SDL_DestroyTexture(s_texBtn3); s_texBtn3 = nullptr; }
  if (s_texBtn7) { SDL_DestroyTexture(s_texBtn7); s_texBtn7 = nullptr; }
  if (s_texBtn9) { SDL_DestroyTexture(s_texBtn9); s_texBtn9 = nullptr; }
  if (s_texBtnMenu) { SDL_DestroyTexture(s_texBtnMenu); s_texBtnMenu = nullptr; }
  if (s_texBtnMap) { SDL_DestroyTexture(s_texBtnMap); s_texBtnMap = nullptr; }
  if (s_texBtnRsk) { SDL_DestroyTexture(s_texBtnRsk); s_texBtnRsk = nullptr; }
  if (s_texBtnRskRound) { SDL_DestroyTexture(s_texBtnRskRound); s_texBtnRskRound = nullptr; }
  if (s_texBtnPrev) { SDL_DestroyTexture(s_texBtnPrev); s_texBtnPrev = nullptr; }
  if (s_texBtnNext) { SDL_DestroyTexture(s_texBtnNext); s_texBtnNext = nullptr; }
  if (s_texBtnEyeOpen) { SDL_DestroyTexture(s_texBtnEyeOpen); s_texBtnEyeOpen = nullptr; }
  if (s_texBtnEyeClosed) { SDL_DestroyTexture(s_texBtnEyeClosed); s_texBtnEyeClosed = nullptr; }
  if (s_texBtnRotate) { SDL_DestroyTexture(s_texBtnRotate); s_texBtnRotate = nullptr; }
  if (s_texBtnAspect) { SDL_DestroyTexture(s_texBtnAspect); s_texBtnAspect = nullptr; }
  if (s_texBtnFps) { SDL_DestroyTexture(s_texBtnFps); s_texBtnFps = nullptr; }
  if (s_texBtnGlow) { SDL_DestroyTexture(s_texBtnGlow); s_texBtnGlow = nullptr; }
  if (s_texBezelZero) { SDL_DestroyTexture(s_texBezelZero); s_texBezelZero = nullptr; }
  if (s_texBezelSlate) { SDL_DestroyTexture(s_texBezelSlate); s_texBezelSlate = nullptr; }
  if (s_texFontOsd) { SDL_DestroyTexture(s_texFontOsd); s_texFontOsd = nullptr; }
  if (s_ttf.texture) {
    SDL_DestroyTexture(s_ttf.texture);
    s_ttf.texture = nullptr;
    s_ttf.initialized = false;
    s_ttf.available = false;
  }
  s_gamepadTexturesLoaded = false;
  if (s_screenTexture) { SDL_DestroyTexture(s_screenTexture); s_screenTexture = nullptr; }
  if (s_renderer) { SDL_DestroyRenderer(s_renderer); s_renderer = nullptr; }
  if (s_window) { SDL_DestroyWindow(s_window); s_window = nullptr; }
  Mix_CloseAudio();
  SDL_Quit();
  Platform::cleanupRomfs();
}

void Platform::cleanupRomfs() {
#ifdef __SWITCH__
  if (s_romfsInitialized) {
    romfsExit();
    s_romfsInitialized = false;
  }
#endif
}

void Platform::toggleBezel() {
  s_bezelMode = static_cast<BezelMode>((s_bezelMode + 1) % BEZEL_COUNT);
  saveSettings();
  loadBezelTextures();
  const char* names[] = {
    "Moldura: Heroes Lore Zero",
    "Moldura: Ardosia Escura",
    "Moldura: Preto Classico"
  };
  showOsdMessage(names[s_bezelMode]);
}

void Platform::toggleFps() {
  if (s_targetFps == 30) {
    s_targetFps = 15;
    showOsdMessage("Taxa de Quadros: 15 FPS (Nostalgia J2ME)");
  } else {
    s_targetFps = 30;
    showOsdMessage("Taxa de Quadros: 30 FPS (Fluido / Padrao)");
  }
  saveSettings();
}

int Platform::getTargetFps() {
  return s_targetFps;
}

void Platform::setAspectMode(int mode, VM* pVm) {
  if (mode < 0 || mode >= ASPECT_COUNT) mode = ASPECT_AUTO;
  s_aspectMode = static_cast<AspectMode>(mode);
  saveSettings();

  int targetW = determineTargetWidth(s_aspectMode);
  if (s_mainThreadId != 0 && (unsigned long)SDL_ThreadID() != s_mainThreadId) {
    s_pendingAspectWidth = targetW;
  } else {
    applyAspectWidth(targetW, pVm ? pVm : s_lastVm);
  }

  if (s_aspectMode == ASPECT_AUTO) {
    if (targetW == SCREEN_W_WIDESCREEN) {
      showOsdMessage("Proporcao: Auto (16:9 Widescreen Detectado)");
    } else {
      showOsdMessage("Proporcao: Auto (3:4 Retrato Detectado)");
    }
  } else if (s_aspectMode == ASPECT_ORIGINAL) {
    showOsdMessage("Proporcao: 3:4 Original (Molduras Soltia)");
  } else {
    showOsdMessage("Proporcao: 16:9 True Widescreen (Mais Mapa)");
  }
}

void Platform::nextAspect(VM* pVm) {
  int next = (static_cast<int>(s_aspectMode) + 1) % ASPECT_COUNT;
  setAspectMode(next, pVm);
}

void Platform::prevAspect(VM* pVm) {
  int prev = (static_cast<int>(s_aspectMode) + ASPECT_COUNT - 1) % ASPECT_COUNT;
  setAspectMode(prev, pVm);
}

int Platform::getAspectMode() {
  return static_cast<int>(s_aspectMode);
}

void Platform::toggleAspect(VM* pVm) {
  nextAspect(pVm);
}

void Platform::toggleFullscreen() {
#ifndef __SWITCH__
  if (!s_window) return;
  s_isFullscreen = !s_isFullscreen;
  SDL_SetWindowFullscreen(s_window, s_isFullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
  saveSettings();
  showOsdMessage(s_isFullscreen ? "Tela Cheia: Ativada" : "Tela Cheia: Modo Janela");
  if (s_lastVm) {
    bool needLock = !s_lastVm->isGilOwner();
    if (needLock) s_lastVm->gilLock();
    setVmStaticBool(*s_lastVm, "bs", "c", true);
    setVmStaticBool(*s_lastVm, "bs", "var_boolean_c", true);
    setVmStaticBool(*s_lastVm, "rpg/a", "a", true);
    setVmStaticBool(*s_lastVm, "rpg/a", "var_boolean_a", true);
    if (needLock) s_lastVm->gilUnlock();
  }
#endif
}

void Platform::showOsdMessage(const std::string& msg) {
  s_osdMessage = msg;
  s_osdExpireTime = SDL_GetTicks() + 2500;
  printf("[OSD] %s\n", msg.c_str());
}

void Platform::framePacerWait() {
  if (s_frameStartCounter == 0) {
    s_frameStartCounter = SDL_GetPerformanceCounter();
    return;
  }

  uint64_t freq = SDL_GetPerformanceFrequency();
  double targetSec = 1.0 / static_cast<double>(s_targetFps);
  uint64_t targetCounts = static_cast<uint64_t>(targetSec * static_cast<double>(freq));

  uint64_t now = SDL_GetPerformanceCounter();
  uint64_t elapsedCounts = now - s_frameStartCounter;

  if (elapsedCounts < targetCounts) {
    double remainingSec = static_cast<double>(targetCounts - elapsedCounts) / static_cast<double>(freq);
    double remainingMs = remainingSec * 1000.0;
    if (remainingMs > 2.0) {
      SDL_Delay(static_cast<Uint32>(remainingMs - 1.5));
    }
    while (true) {
      now = SDL_GetPerformanceCounter();
      if ((now - s_frameStartCounter) >= targetCounts) break;
      SDL_Delay(0);
    }
  }

  s_frameStartCounter = SDL_GetPerformanceCounter();
}

void Platform::rumble(float strength, int durationMs) {
  uint16_t low = (uint16_t)(std::min(1.0f, std::max(0.0f, strength)) * 0xFFFF);
  uint16_t high = (uint16_t)(std::min(1.0f, std::max(0.0f, strength)) * 0x7FFF);
  for (auto* pad : s_controllers) {
    if (pad) {
      SDL_GameControllerRumble(pad, low, high, durationMs);
    }
  }
}

bool Platform::shouldQuit() {
#ifdef __SWITCH__
  if (!appletMainLoop()) return true;
#endif
  return s_quit;
}

std::vector<uint8_t> Platform::readAsset(const std::string& path) {
  if (path.empty()) return {};

  std::string clean = path;
  while (!clean.empty() && (clean[0] == '/' || clean[0] == '\\')) {
    clean = clean.substr(1);
  }

  // Intercepta leitura de assets localizados quando idioma ativo != "en" (Passo 10)
  if (s_currentLanguage != "en") {
    std::string rel = clean;
    // Remove possíveis prefixos de ambiente/diretório de dados:
    const char* stripPrefixes[] = {
      "romfs:/",
      "reference/extracted/",
      "../reference/extracted/",
      "extracted/",
      "../extracted/",
      "assets/",
      "../assets/"
    };
    bool stripped = true;
#ifdef __APPLE__
    {
      static std::string s_appleStrip;
      if (s_appleStrip.empty()) {
        char* bp = SDL_GetBasePath();
        if (bp) {
          s_appleStrip = bp;
          SDL_free(bp);
          while (!s_appleStrip.empty() && s_appleStrip[0] == '/') s_appleStrip = s_appleStrip.substr(1);
        }
      }
      if (!s_appleStrip.empty()) {
        std::string pfxAssets = s_appleStrip + "assets/";
        if (rel.rfind(pfxAssets, 0) == 0) {
          rel = rel.substr(pfxAssets.size());
        } else if (rel.rfind(s_appleStrip, 0) == 0) {
          rel = rel.substr(s_appleStrip.size());
        }
      }
    }
#endif
    while (stripped) {
      stripped = false;
      for (const char* pfx : stripPrefixes) {
        size_t plen = strlen(pfx);
        if (rel.rfind(pfx, 0) == 0) {
          rel = rel.substr(plen);
          while (!rel.empty() && (rel[0] == '/' || rel[0] == '\\')) rel = rel.substr(1);
          stripped = true;
          break;
        }
      }
    }

    bool isLangAsset = false;
    if (rel.rfind("t/", 0) == 0 && rel.size() >= 4 && rel.compare(rel.size() - 4, 4, ".tdf") == 0) {
      isLangAsset = true;
    } else if (rel.rfind("m/", 0) == 0 || rel.rfind("en/edf", 0) == 0) {
      isLangAsset = true;
    }

    if (isLangAsset) {
      std::string cand1 = "assets/lang/" + s_currentLanguage + "/" + rel;
      SDL_RWops* rwLang = SDL_RWFromFile(cand1.c_str(), "rb");
      if (!rwLang) {
        std::string cand2 = "../assets/lang/" + s_currentLanguage + "/" + rel;
        rwLang = SDL_RWFromFile(cand2.c_str(), "rb");
      }
      if (!rwLang) {
        std::string cand3 = "lang/" + s_currentLanguage + "/" + rel;
        rwLang = SDL_RWFromFile(cand3.c_str(), "rb");
      }
#ifdef __APPLE__
      if (!rwLang) {
        static std::string s_appleBaseLang;
        if (s_appleBaseLang.empty()) {
          char* bp = SDL_GetBasePath();
          if (bp) {
            s_appleBaseLang = bp;
            SDL_free(bp);
          }
        }
        if (!s_appleBaseLang.empty()) {
          std::string candAp = s_appleBaseLang + "assets/lang/" + s_currentLanguage + "/" + rel;
          rwLang = SDL_RWFromFile(candAp.c_str(), "rb");
          if (!rwLang) {
            candAp = s_appleBaseLang + "lang/" + s_currentLanguage + "/" + rel;
            rwLang = SDL_RWFromFile(candAp.c_str(), "rb");
          }
        }
      }
#endif
#ifdef __SWITCH__
      if (!rwLang) {
        std::string candSw = "romfs:/assets/lang/" + s_currentLanguage + "/" + rel;
        rwLang = SDL_RWFromFile(candSw.c_str(), "rb");
      }
      if (!rwLang) {
        std::string candSw2 = "romfs:/lang/" + s_currentLanguage + "/" + rel;
        rwLang = SDL_RWFromFile(candSw2.c_str(), "rb");
      }
#endif
      if (rwLang) {
        Sint64 sz = SDL_RWsize(rwLang);
        if (sz >= 0) {
          std::vector<uint8_t> buf(static_cast<size_t>(sz));
          size_t rd = SDL_RWread(rwLang, buf.data(), 1, static_cast<size_t>(sz));
          SDL_RWclose(rwLang);
          if (rd != static_cast<size_t>(sz)) buf.resize(rd);
          boot_log("[Lang] Interceptado asset localizado: '%s' -> '%s' (%zu bytes)\n", path.c_str(), rel.c_str(), buf.size());
          return buf;
        }
        SDL_RWclose(rwLang);
      }
    }
  }

  // 1. Tenta o caminho exato
  SDL_RWops* rw = SDL_RWFromFile(clean.c_str(), "rb");
  
  // 2. Se falhar e começar com "./", tenta sem
  if (!rw && clean.rfind("./", 0) == 0) {
    rw = SDL_RWFromFile(clean.substr(2).c_str(), "rb");
  }
  
  // 3. Tenta prefixando "assets/"
  if (!rw) {
    std::string alt = "assets/" + clean;
    rw = SDL_RWFromFile(alt.c_str(), "rb");
  }

  // 4. Tenta prefixando "../assets/"
  if (!rw) {
    std::string alt = "../assets/" + clean;
    rw = SDL_RWFromFile(alt.c_str(), "rb");
  }

  // 5. Tenta prefixando "reference/extracted/"
  if (!rw) {
    std::string alt = "reference/extracted/" + clean;
    rw = SDL_RWFromFile(alt.c_str(), "rb");
  }

  // 6. Tenta prefixando "../reference/extracted/"
  if (!rw) {
    std::string alt = "../reference/extracted/" + clean;
    rw = SDL_RWFromFile(alt.c_str(), "rb");
  }

#ifdef __APPLE__
  // No macOS (.app/Contents/Resources/) e iOS (.app/), busca via SDL_GetBasePath()
  if (!rw) {
    static std::string s_appleBasePath;
    if (s_appleBasePath.empty()) {
      char* bp = SDL_GetBasePath();
      if (bp) {
        s_appleBasePath = bp;
        SDL_free(bp);
      }
    }
    if (!s_appleBasePath.empty()) {
      std::string alt = s_appleBasePath + "assets/" + clean;
      rw = SDL_RWFromFile(alt.c_str(), "rb");
      if (!rw) {
        alt = s_appleBasePath + clean;
        rw = SDL_RWFromFile(alt.c_str(), "rb");
      }
    }
  }
#endif

#ifdef __SWITCH__
  // 5. No Nintendo Switch, tenta via romfs:/
  if (!rw) {
    std::string alt = "romfs:/" + clean;
    rw = SDL_RWFromFile(alt.c_str(), "rb");
  }
  if (!rw) {
    std::string alt = "romfs:/reference/extracted/" + clean;
    rw = SDL_RWFromFile(alt.c_str(), "rb");
  }
  if (!rw) {
    std::string alt = "romfs:/extracted/" + clean;
    rw = SDL_RWFromFile(alt.c_str(), "rb");
  }
  if (!rw) {
    std::string alt = "romfs:/assets/" + clean;
    rw = SDL_RWFromFile(alt.c_str(), "rb");
  }
  if (!rw) {
    std::string alt = "romfs:/ui/" + clean;
    rw = SDL_RWFromFile(alt.c_str(), "rb");
  }
#endif

  // 6. Tenta em ../assets/ ou ../reference/extracted/
  if (!rw) {
    std::string alt = "../" + clean;
    rw = SDL_RWFromFile(alt.c_str(), "rb");
  }

  if (!rw) return {};

  Sint64 size = SDL_RWsize(rw);
  if (size <= 0) {
    SDL_RWclose(rw);
    return {};
  }

  std::vector<uint8_t> data(static_cast<size_t>(size));
  size_t readBytes = SDL_RWread(rw, data.data(), 1, static_cast<size_t>(size));
  SDL_RWclose(rw);

  if (readBytes != static_cast<size_t>(size)) {
    data.resize(readBytes);
  }
  return data;
}

std::string Platform::getStorageDir() {
#ifdef __SWITCH__
  mkdir("sdmc:/switch", 0777);
  mkdir("sdmc:/switch/heroes_lore_zero", 0777);
  return "sdmc:/switch/heroes_lore_zero";
#elif defined(__ANDROID__)
  const char* path = SDL_AndroidGetInternalStoragePath();
  if (path && path[0] != '\0') return std::string(path);
  return ".";
#elif defined(__APPLE__)
  char* pref = SDL_GetPrefPath("DavidKalilBraga", "HeroesLoreZero");
  if (pref && pref[0] != '\0') {
    std::string dir(pref);
    SDL_free(pref);
    while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
    return dir;
  }
  if (pref) SDL_free(pref);
  return ".";
#elif defined(__linux__)
  const char* xdg = getenv("XDG_DATA_HOME");
  std::string dir;
  if (xdg && xdg[0] != '\0') {
    dir = std::string(xdg) + "/heroes_lore_zero";
  } else {
    const char* home = getenv("HOME");
    if (home && home[0] != '\0') {
      dir = std::string(home) + "/.local/share/heroes_lore_zero";
    } else {
      dir = "/tmp/heroes_lore_zero";
    }
  }
  mkdir(dir.c_str(), 0777);
  return dir;
#else
  if (!s_executablePath.empty()) {
    std::filesystem::path p(s_executablePath);
    if (p.has_parent_path()) {
      return p.parent_path().string();
    }
  }
  return ".";
#endif
}

std::string Platform::getRmsDir(VM* vm) {
  static std::string s_cachedRmsDir;

  std::string base = getStorageDir();
  if (base != ".") {
    std::string d = base + "/rms";
    std::error_code ec;
    std::filesystem::create_directories(d, ec);
    return d;
  }

  // No PC (Windows/Desktop onde getStorageDir() retorna ".")
  if (!s_cachedRmsDir.empty() && std::filesystem::exists(s_cachedRmsDir)) {
    return s_cachedRmsDir;
  }

  // Procura pastas RMS que já possuam saves de jogo (.rms)
  const char* candidates[] = {
    "rms",
    "build/rms",
    "assets/rms",
    "build/assets/rms",
    "reference/extracted/rms",
    "build/reference/extracted/rms",
    "../reference/extracted/rms",
    "../assets/rms"
  };
  for (const char* c : candidates) {
    if (std::filesystem::exists(std::string(c) + "/HOL.slot1.rms") ||
        std::filesystem::exists(std::string(c) + "/HOL.gamestore.rms") ||
        std::filesystem::exists(std::string(c) + "/HOL.OPT.rms") ||
        std::filesystem::exists(std::string(c) + "/HOL.gamedata1.rms")) {
      s_cachedRmsDir = c;
      return c;
    }
  }

  if (vm && !vm->dataDir.empty()) {
    std::string d = vm->dataDir + "/rms";
    std::error_code ec;
    std::filesystem::create_directories(d, ec);
    s_cachedRmsDir = d;
    return d;
  }

  if (std::filesystem::exists("assets")) {
    s_cachedRmsDir = "assets/rms";
  } else if (std::filesystem::exists("build/assets")) {
    s_cachedRmsDir = "build/assets/rms";
  } else if (std::filesystem::exists("reference/extracted")) {
    s_cachedRmsDir = "reference/extracted/rms";
  } else {
    s_cachedRmsDir = "rms";
  }

  std::error_code ec;
  std::filesystem::create_directories(s_cachedRmsDir, ec);
  return s_cachedRmsDir;
}

void Platform::checkForUpdates() {
  Updater::checkAsync(true);
}

void Platform::drawTextColored(void* rendererPtr, const std::string& text, int x, int y, int fontSize, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  SDL_Renderer* rend = (SDL_Renderer*)rendererPtr;
  if (!rend) rend = s_renderer;
  if (!rend || text.empty()) return;

  if (initTtfFont(rend) && s_ttf.available) {
    float scale = (float)fontSize / s_ttf.bakedSize;
    float curX = (float)x;
    float baselineY = (float)y + fontSize * 0.82f;

    SDL_SetTextureColorMod(s_ttf.texture, r, g, b);
    SDL_SetTextureAlphaMod(s_ttf.texture, a);

    for (size_t i = 0; i < text.length(); ) {
      uint32_t cp = decodeNextUtf8(text, i);
      if (cp == ' ') {
        curX += (14.0f * scale);
        continue;
      }
      if (cp < 32 || cp > 255) continue;
      const auto& b = s_ttf.bakedChars[cp - 32];

      SDL_Rect src = { (int)b.x0, (int)b.y0, (int)(b.x1 - b.x0), (int)(b.y1 - b.y0) };
      SDL_Rect dst = {
        (int)std::round(curX + b.xoff * scale),
        (int)std::round(baselineY + b.yoff * scale),
        (int)std::round((b.x1 - b.x0) * scale),
        (int)std::round((b.y1 - b.y0) * scale)
      };
      SDL_RenderCopy(rend, s_ttf.texture, &src, &dst);
      curX += (b.xadvance * scale);
    }
    return;
  }

  Platform::drawText(rend, text, x, y, (int)(fontSize * 0.60f), fontSize, a);
}

void Platform::drawText(void* rendererPtr, const std::string& text, int x, int y, int charW, int charH, uint8_t alpha, int stepX) {
  SDL_Renderer* rend = (SDL_Renderer*)rendererPtr;
  if (!rend) rend = s_renderer;
  if (!rend || text.empty()) return;

  if (initTtfFont(rend) && s_ttf.available) {
    int fontSize = charH > 0 ? charH : charW;
    drawTextColored(rend, text, x, y, fontSize, 255, 255, 255, alpha);
    return;
  }

  if (!s_texFontOsd) {
    s_texFontOsd = loadRgbaTexture("font_osd");
  }
  if (!s_texFontOsd) return;

  int texW = 0, texH = 0;
  SDL_QueryTexture(s_texFontOsd, nullptr, nullptr, &texW, &texH);
  int srcCellW = (texW > 0) ? (texW / 16) : 22;
  int srcCellH = (texH > 0) ? (texH / 6) : 36;

  if (stepX <= 0) {
    stepX = charW;
  }

  SDL_SetTextureAlphaMod(s_texFontOsd, alpha);
  for (size_t i = 0; i < text.length(); i++) {
    char c = text[i];
    if (c < 32 || c > 126) c = ' ';
    int idx = c - 32;
    int col = idx % 16;
    int row = idx / 16;
    SDL_Rect src = { col * srcCellW, row * srcCellH, srcCellW, srcCellH };
    SDL_Rect dst = { x + (int)i * stepX, y, charW, charH };
    SDL_RenderCopy(rend, s_texFontOsd, &src, &dst);
  }
}

int Platform::getTextWidth(const std::string& text, int charW, int stepX) {
  if (text.empty()) return 0;
  if (!s_ttf.available && s_renderer) {
    initTtfFont(s_renderer);
  }
  if (s_ttf.available) {
    int fontSize = charW;
    float scale = (float)fontSize / s_ttf.bakedSize;
    float totalW = 0.0f;
    for (size_t i = 0; i < text.length(); ) {
      uint32_t cp = decodeNextUtf8(text, i);
      if (cp == ' ') {
        totalW += (14.0f * scale);
        continue;
      }
      if (cp < 32 || cp > 255) continue;
      const auto& b = s_ttf.bakedChars[cp - 32];
      totalW += (b.xadvance * scale);
    }
    return (int)std::ceil(totalW);
  }
  if (stepX <= 0) stepX = charW;
  return (int)(text.length() - 1) * stepX + charW;
}

// -------------------------------------------------------------
// Passo 10: Localização e Gerenciamento de Idiomas (Heroes Lore: Zero)
// -------------------------------------------------------------
static std::unordered_map<Instance*, std::string> s_chInstances;

std::string Platform::getCurrentLanguage() {
  return s_currentLanguage;
}

void Platform::setLanguage(const std::string& langCode) {
  s_currentLanguage = langCode;
  saveSettings();
}

std::vector<std::string> Platform::getAvailableLanguages() {
  std::vector<std::string> langs = { "pt", "en" };
  // Verifica dinamicamente se existem outras pastas de idioma em assets/lang/
  try {
    std::string base = "assets/lang";
    if (!std::filesystem::exists(base)) base = "../assets/lang";
    if (std::filesystem::exists(base)) {
      for (const auto& entry : std::filesystem::directory_iterator(base)) {
        if (entry.is_directory()) {
          std::string code = entry.path().filename().string();
          if (code != "pt" && code != "en" && !code.empty()) {
            langs.push_back(code);
          }
        }
      }
    }
  } catch (...) {}
  return langs;
}

std::string Platform::getLanguageDisplayName(const std::string& langCode) {
  if (langCode == "pt" || langCode == "pt_br") return "Portugues";
  if (langCode == "en") return "English";
  if (langCode == "es") return "Espanol";
  if (langCode == "it") return "Italiano";
  if (langCode == "de") return "Deutsch";
  if (langCode == "fr") return "Francais";
  if (langCode == "ja") return "Japanese";
  if (langCode == "ko") return "Korean";
  return langCode;
}

void Platform::nextLanguage(VM* vm) {
  auto langs = getAvailableLanguages();
  if (langs.empty()) return;
  int cur = 0;
  for (size_t i = 0; i < langs.size(); ++i) {
    if (s_currentLanguage == langs[i]) { cur = (int)i; break; }
  }
  cur = (cur + 1) % langs.size();
  s_currentLanguage = langs[cur];
  saveSettings();
  if (vm) reloadLanguage(*vm);
  showOsdMessage(std::string(s_currentLanguage == "pt" ? "Idioma: " : "Language: ") + getLanguageDisplayName(s_currentLanguage));
}

void Platform::prevLanguage(VM* vm) {
  auto langs = getAvailableLanguages();
  if (langs.empty()) return;
  int cur = 0;
  for (size_t i = 0; i < langs.size(); ++i) {
    if (s_currentLanguage == langs[i]) { cur = (int)i; break; }
  }
  cur = (cur + (int)langs.size() - 1) % langs.size();
  s_currentLanguage = langs[cur];
  saveSettings();
  if (vm) reloadLanguage(*vm);
  showOsdMessage(std::string(s_currentLanguage == "pt" ? "Idioma: " : "Language: ") + getLanguageDisplayName(s_currentLanguage));
}

void Platform::registerChInstance(Instance* inst, const std::string& path) {
  if (inst) {
    s_chInstances[inst] = path;
  }
}

void Platform::reloadSingleCh(VM& vm, Instance* inst, const std::string& path) {
  if (!inst) return;
  std::string tdfPath = path;
  if (tdfPath.rfind(".tdf") == std::string::npos) {
    tdfPath += ".tdf";
  }
  std::vector<uint8_t> data = Platform::readAsset(tdfPath);
  if (data.empty()) return;

  int count = data[0] & 0xFF;
  Array* arr = vm.newRefArray(count);
  int pos = 1;
  for (int i = 0; i < count && pos + 2 <= (int)data.size(); ++i) {
    int len = ((data[pos] & 0xFF) << 8) | (data[pos + 1] & 0xFF);
    pos += 2;
    if (pos + len > (int)data.size()) break;
    Array* bArr = vm.newArray('B', len);
    memcpy(bArr->data.data(), data.data() + pos, len);
    arr->refs()[i] = bArr;
    pos += len;
  }

  ClassInfo* chClass = inst->cls;
  if (!chClass) return;
  FieldInfo* fShort = vm.findField(chClass, "a:S");
  FieldInfo* fArr = vm.findField(chClass, "a:[Ljava/lang/Object;");
  if (fShort && fShort->index >= 0 && fShort->index < (int)inst->f.size()) {
    inst->f[fShort->index].i = count;
  }
  if (fArr && fArr->index >= 0 && fArr->index < (int)inst->f.size()) {
    inst->f[fArr->index].o = arr;
  }
}



void Platform::reloadLanguage(VM& vm) {
  bool needUnlock = false;
  if (!vm.isGilOwner()) {
    vm.gilLock();
    needUnlock = true;
  }

  try {
    // 1. Recarrega todas as instâncias ativas de ch registradas no jogo
    for (auto it = s_chInstances.begin(); it != s_chInstances.end(); ) {
      Instance* inst = it->first;
      if (vm.objSet.count(inst) > 0) {
        reloadSingleCh(vm, inst, it->second);
        ++it;
      } else {
        it = s_chInstances.erase(it);
      }
    }

    // 2. Recarrega explicitamente os campos estáticos de ch em rpg/e e ax por segurança
    ClassInfo* rpgE = vm.findClass("rpg/e");
    if (rpgE) {
      struct StaticCh { const char* field; const char* file; };
      static const StaticCh eFields[] = {
        {"b:Lch;", "/t/com"}, {"c:Lch;", "/t/m"}, {"d:Lch;", "/t/c"},
        {"a:Lch;", "/t/lot"}, {"g:Lch;", "/t/it"}, {"e:Lch;", "/t/h"},
        {"f:Lch;", "/t/a"}, {"h:Lch;", "/t/nui"}, {"i:Lch;", "/t/sm"},
        {"j:Lch;", "/t/qm"}, {"k:Lch;", "/t/qs"}
      };
      for (const auto& sc : eFields) {
        FieldInfo* fi = vm.findField(rpgE, sc.field);
        if (fi && fi->isStatic && fi->index >= 0 && fi->index < (int)rpgE->statics.size()) {
          Object* o = rpgE->statics[fi->index].o;
          if (o && o->kind == K_INST) {
            reloadSingleCh(vm, static_cast<Instance*>(o), sc.file);
          }
        }
      }
    }

    ClassInfo* axClass = vm.findClass("ax");
    if (axClass) {
      FieldInfo* fA = vm.findField(axClass, "a:Lch;");
      if (fA && fA->isStatic && fA->index >= 0 && fA->index < (int)axClass->statics.size()) {
        Object* o = axClass->statics[fA->index].o;
        if (o && o->kind == K_INST) reloadSingleCh(vm, static_cast<Instance*>(o), "/t/gm");
      }
      FieldInfo* fB = vm.findField(axClass, "b:Lch;");
      if (fB && fB->isStatic && fB->index >= 0 && fB->index < (int)axClass->statics.size()) {
        Object* o = axClass->statics[fB->index].o;
        if (o && o->kind == K_INST && s_chInstances.count(static_cast<Instance*>(o))) {
          reloadSingleCh(vm, static_cast<Instance*>(o), s_chInstances[static_cast<Instance*>(o)]);
        }
      }
      FieldInfo* fC = vm.findField(axClass, "c:Lch;");
      if (fC && fC->isStatic && fC->index >= 0 && fC->index < (int)axClass->statics.size()) {
        Object* o = axClass->statics[fC->index].o;
        if (o && o->kind == K_INST && s_chInstances.count(static_cast<Instance*>(o))) {
          reloadSingleCh(vm, static_cast<Instance*>(o), s_chInstances[static_cast<Instance*>(o)]);
        }
      }
    }

    // 3. Recarrega diálogos do mapa atual em db.a:[[B
    ClassInfo* diClass = vm.findClass("di");
    if (diClass) {
      FieldInfo* fMapId = vm.findField(diClass, "a:B");
      if (fMapId && fMapId->isStatic && fMapId->index >= 0 && fMapId->index < (int)diClass->statics.size()) {
        int mapId = diClass->statics[fMapId->index].i & 0xFF;
        std::string mapPath;
        if (mapId < 100) {
          mapPath = std::string("m/m/") + (mapId < 10 ? "0" : "") + std::to_string(mapId) + ".m";
        } else {
          int n3 = mapId % 10;
          char letter = 'a' + ((mapId - n3) / 10 - 10);
          mapPath = std::string("m/m2/") + letter + std::to_string(n3) + ".m";
        }

        std::vector<uint8_t> mData = Platform::readAsset(mapPath);
        if (!mData.empty()) {
          // Extrai diálogos do mapa compilado no final do arquivo
          int fileLen = (int)mData.size();
          for (int off = std::max(0, fileLen - 50000); off < fileLen - 1; ++off) {
            int num = mData[off];
            if (num <= 0) continue;
            int pos = off + 1;
            if (pos + num > fileLen) continue;
            std::vector<int> lens(num);
            int totalStrBytes = 0;
            for (int i = 0; i < num; ++i) {
              lens[i] = mData[pos + i];
              totalStrBytes += lens[i] + 1;
            }
            if (pos + num + totalStrBytes == fileLen) {
              ClassInfo* dbClass = vm.findClass("db");
              if (dbClass) {
                FieldInfo* fDbA = vm.findField(dbClass, "a:[[B");
                if (fDbA && fDbA->isStatic && fDbA->index >= 0 && fDbA->index < (int)dbClass->statics.size()) {
                  Array* outerArr = vm.newRefArray(num);
                  int strPos = pos + num;
                  for (int i = 0; i < num; ++i) {
                    Array* bLine = vm.newArray('B', lens[i]);
                    memcpy(bLine->data.data(), mData.data() + strPos, lens[i]);
                    outerArr->refs()[i] = bLine;
                    strPos += lens[i] + 1;
                  }
                  dbClass->statics[fDbA->index].o = outerArr;
                }
              }
              break;
            }
          }
        }
      }
    }

    // 4. Marca dirty flags de repintura total
    ClassInfo* nClass = vm.findClass("n");
    if (nClass) {
      FieldInfo* fNa = vm.findField(nClass, "a:Z");
      if (fNa && fNa->isStatic && fNa->index >= 0 && fNa->index < (int)nClass->statics.size()) {
        nClass->statics[fNa->index].i = 1;
      }
    }
    ClassInfo* rpgA = vm.findClass("rpg/a");
    if (rpgA) {
      FieldInfo* fRa = vm.findField(rpgA, "a:Z");
      if (fRa && fRa->isStatic && fRa->index >= 0 && fRa->index < (int)rpgA->statics.size()) {
        rpgA->statics[fRa->index].i = 1;
      }
    }
    ClassInfo* gClass = vm.findClass("g");
    if (gClass) {
      FieldInfo* fGa = vm.findField(gClass, "a:Z");
      if (fGa && fGa->isStatic && fGa->index >= 0 && fGa->index < (int)gClass->statics.size()) {
        gClass->statics[fGa->index].i = 1;
      }
    }
    ClassInfo* bsClass = vm.findClass("bs");
    if (bsClass) {
      FieldInfo* fBsC = vm.findField(bsClass, "c:Z");
      if (fBsC && fBsC->isStatic && fBsC->index >= 0 && fBsC->index < (int)bsClass->statics.size()) {
        bsClass->statics[fBsC->index].i = 1;
      }
    }

    // 5. Atualiza strings de texto hardcoded no bytecode para o novo idioma
    updateHardcodedLanguageStrings(vm);
  } catch (const std::exception& ex) {
    fprintf(stderr, "[Platform] Erro ao recarregar idioma: %s\n", ex.what());
  } catch (...) {}

  if (needUnlock) {
    vm.gilUnlock();
  }
}

void Platform::openCloudSave(VM* vm) {
  CloudSave::openModal(vm);
}

bool Platform::isModalOrCooldownActive() {
  if (Updater::isPromptActive() || CloudSave::isModalActive()) return true;
  if (SDL_GetTicks() - s_modalClosedTime < 350) return true;
  return false;
}

} // namespace hl
