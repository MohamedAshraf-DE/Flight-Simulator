#define SDL_MAIN_HANDLED
#include <GL/glew.h>
#include <SDL.h>
#include <SDL_opengl.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <thread>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "../lib/imgui/imgui.h"
#include "../lib/imgui/imgui_impl_opengl3.h"
#include "../lib/imgui/imgui_impl_sdl2.h"
#include "ai.h"
#include "aircraft.h"
#include "atmosphere.h"
#include "collider.h"
#include "flightmodel.h"
#include "gfx.h"
#include "hud.h"
#include "music.h"
#include "phi.h"
#include "pid.h"
#include "postfx.h"
#include "ring_challenge.h"
#include "ring_renderer.h"
#include "sfx.h"
#include "terrain.h"

#ifdef _WIN32
// Ask hybrid-graphics laptops (NVIDIA Optimus / AMD PowerXpress) to run this executable on the discrete GPU.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

using std::cout;
using std::endl;
using std::make_shared;
using std::shared_ptr;

std::string USAGE = R"(
Usage: 

P       pause game
O       toggle camera
I       toggle wireframe terrain
WASD    control pitch and roll
EQ      control yaw
JK      control thrust
NM      control trim

Display:
F1      show / hide controls overlay
F2      mute / unmute music
F3 F4   music volume down / up
F11     toggle fullscreen (also Alt+Enter)
H       show / hide HUD
C       cycle cloud cover
[ ]     lower / raise the sun
F12     save screenshot (screenshots/*.bmp)

Ring Challenge:
F5      switch Free Flight / Ring Challenge (fly through 10 rings, +100 points and a speed boost each)
F6      restart the Ring Challenge from the start gate

Command line:
--width W --height H   window size (default 1600 x 900)
--fullscreen           start in fullscreen
--msaa N               MSAA samples (0, 2, 4, 8; default 4)
--vsync                enable vertical sync
--benchmark S          run S seconds, print frame statistics and exit
--screenshot FILE      save a screenshot (.bmp) after --delay seconds (default 5) and exit
--spawn X Y Z          start position (default 0 3300 8000, south of the centre, facing the mountains)
--heading DEG          initial compass heading (default 180 = south)
--throttle T           initial throttle 0..1
--orbit                start with the orbit camera
--sun ELEV AZIM        sun elevation and azimuth in degrees (default 7 205, low sun ahead)
--clouds C             cloud coverage 0..1 (default 0.45)
--no-music             start without background music (assets/music/background.mp3)
--challenge            start in Ring Challenge mode

Testing (Ring Challenge):
--autopilot [KMH]      test pilot flies the course with normal stick inputs (default 550 km/h)
--capture DIR          save screenshots of every ring pass (+ boost) and of the completion screen into DIR
--exit-on-complete     quit 4 s after the course is completed
--fps-limit N          cap the frame rate (for frame-rate independence checks)
)";

// Debug only. 0 (default): the sim always uses the new presentation (atmospheric sky, terrain shading,
// haze, clouds, HDR post-processing, vector HUD). 1: also builds the original presentation paths for
// comparison: the photo skybox (V key) and switching post-processing off (B key).
#define LEGACY_VISUALS 0

#define CLIPMAP            1
#define SKYBOX             LEGACY_VISUALS  // original photo skybox (debug only)
#define SMOOTH_CAMERA      1
#define NPC_AIRCRAFT       0
#define SHOW_MASS_ELEMENTS 0
#define USE_PID            1
#define PS1_RESOLUTION     0
#define DEBUG_INFO         0
#define CLASSIC_HUD        0  // debug only. 1: also draw the original ImGui telemetry window
#define LEGACY_HUD_MARKERS 0  // debug only. 1: original 3D billboard cross / flight path marker

/* select flightmodel */
#define FAST_JET    0
#define CESSNA      1
#define FLIGHTMODEL FAST_JET

#if PS1_RESOLUTION
constexpr glm::ivec2 RESOLUTION{640, 480};
#else
constexpr glm::ivec2 RESOLUTION{1600, 900};  // default window size (resizable, F11 for fullscreen)
#endif

// launch options (see USAGE)
struct Options {
  glm::ivec2 resolution = RESOLUTION;
  bool fullscreen = false, vsync = false, orbit = false, music = true;
  int msaa = 4;
  float benchmark = 0.0f;  // seconds, 0 = off
  std::string screenshot;  // file name, empty = off
  float screenshot_delay = 5.0f;
  // default start scene: 8 km south of the map centre at 3300 m, heading south towards the mountain ridges,
  // with a low sun (7 degrees) just right of the nose (the "after_mountains" / "after_low_sun" look)
  glm::vec3 spawn{0.0f, 3300.0f, 8000.0f};
  float heading = 180.0f;
  float throttle = -1.0f;  // < 0: keep the default
  float sun_elevation = 7.0f, sun_azimuth = 205.0f;
  float clouds = 0.45f;
  bool challenge = false, autopilot = false, exit_on_complete = false;
  float autopilot_speed = 550.0f;
  std::string capture_dir;  // empty = off
  float fps_limit = 0.0f;   // 0 = unlimited
};

Options parse_options(int argc, char** argv)
{
  Options o;
  auto next = [&](int& i) { return (i + 1 < argc) ? std::string(argv[++i]) : std::string("0"); };
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--width")
      o.resolution.x = std::stoi(next(i));
    else if (a == "--height")
      o.resolution.y = std::stoi(next(i));
    else if (a == "--fullscreen")
      o.fullscreen = true;
    else if (a == "--vsync")
      o.vsync = true;
    else if (a == "--orbit")
      o.orbit = true;
    else if (a == "--no-music")
      o.music = false;
    else if (a == "--challenge")
      o.challenge = true;
    else if (a == "--exit-on-complete")
      o.exit_on_complete = true;
    else if (a == "--capture")
      o.capture_dir = next(i);
    else if (a == "--fps-limit")
      o.fps_limit = std::stof(next(i));
    else if (a == "--autopilot") {
      o.autopilot = o.challenge = true;
      if (i + 1 < argc && argv[i + 1][0] != '-') o.autopilot_speed = std::stof(argv[++i]);
    } else if (a == "--msaa")
      o.msaa = std::stoi(next(i));
    else if (a == "--benchmark")
      o.benchmark = std::stof(next(i));
    else if (a == "--screenshot")
      o.screenshot = next(i);
    else if (a == "--delay")
      o.screenshot_delay = std::stof(next(i));
    else if (a == "--heading")
      o.heading = std::stof(next(i));
    else if (a == "--throttle")
      o.throttle = std::stof(next(i));
    else if (a == "--clouds")
      o.clouds = std::stof(next(i));
    else if (a == "--spawn") {
      o.spawn.x = std::stof(next(i));
      o.spawn.y = std::stof(next(i));
      o.spawn.z = std::stof(next(i));
    } else if (a == "--sun") {
      o.sun_elevation = std::stof(next(i));
      o.sun_azimuth = std::stof(next(i));
    } else
      std::cout << "unknown option " << a << std::endl;
  }
  return o;
}

// saves the current window framebuffer as a 24 bit BMP (no external image library needed)
bool save_screenshot(const std::string& path, int width, int height)
{
  const int row = (width * 3 + 3) & ~3;
  std::vector<uint8_t> pixels(static_cast<size_t>(row) * height);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  glReadBuffer(GL_BACK);
  glReadPixels(0, 0, width, height, GL_BGR, GL_UNSIGNED_BYTE, pixels.data());  // bottom-up rows, like BMP

  std::ofstream file(path, std::ios::binary);
  if (!file) return false;
  auto u32 = [&](uint32_t v) { file.write(reinterpret_cast<const char*>(&v), 4); };
  auto u16 = [&](uint16_t v) { file.write(reinterpret_cast<const char*>(&v), 2); };
  file.write("BM", 2);
  u32(54 + static_cast<uint32_t>(pixels.size())), u32(0), u32(54);
  u32(40), u32(width), u32(height), u16(1), u16(24), u32(0), u32(static_cast<uint32_t>(pixels.size()));
  u32(2835), u32(2835), u32(0), u32(0);
  file.write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
  return true;
}

struct Joystick {
  int num_axis{0}, num_hats{0}, num_buttons{0};
  float aileron{0.0f}, elevator{0.0f}, rudder{0.0f}, throttle{0.0f}, trim{0.0f};

  // scale from int16 to -1.0, 1.0
  inline static float scale(int16_t value)
  {
    constexpr int16_t max_value = std::numeric_limits<int16_t>::max();
    return static_cast<float>(value) / static_cast<float>(max_value);
  }
};

struct GameObject {
  AircraftMesh transform;
  Airplane& airplane;
  // collider::Sphere collider;

  void update(float dt) { transform.set_transform(airplane.position, airplane.rotation); }
};

void get_keyboard_state(Joystick& joystick, phi::Seconds dt);

int main(int argc, char** argv)
{
  const Options options = parse_options(argc, argv);

  // render at the real pixel resolution on high-DPI displays (no blurry OS scaling)
  SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
  SDL_Init(SDL_INIT_EVERYTHING);

  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

  Uint32 window_flags_sdl = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
  if (options.fullscreen) window_flags_sdl |= SDL_WINDOW_FULLSCREEN_DESKTOP;
  SDL_Window* window = SDL_CreateWindow("Flightsim", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                        options.resolution.x, options.resolution.y, window_flags_sdl);
  SDL_SetWindowMinimumSize(window, 640, 360);

  SDL_GLContext context = SDL_GL_CreateContext(window);
  glewExperimental = GL_TRUE;

  if (GLEW_OK != glewInit()) return -1;
  SDL_GL_SetSwapInterval(options.vsync ? 1 : 0);

  // actual size of the framebuffer in pixels
  glm::ivec2 screen;
  SDL_GL_GetDrawableSize(window, &screen.x, &screen.y);

  std::cout << glGetString(GL_VERSION) << std::endl;
  std::cout << glGetString(GL_SHADING_LANGUAGE_VERSION) << std::endl;
  std::cout << glGetString(GL_VENDOR) << std::endl;
  std::cout << glGetString(GL_RENDERER) << std::endl;

  std::cout << USAGE << std::endl;

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();

  glViewport(0, 0, screen.x, screen.y);
  glEnable(GL_DEPTH_TEST);
  glEnable(GL_MULTISAMPLE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

  // SDL options
  SDL_ShowCursor(SDL_FALSE);
  SDL_CaptureMouse(SDL_TRUE);
  SDL_SetRelativeMouseMode(SDL_TRUE);

  ImGui_ImplSDL2_InitForOpenGL(window, context);
  ImGui_ImplOpenGL3_Init();

  Joystick joystick;

  // use pid for keyboard control
  PID pitch_control_pid(1.0f, 0.0f, 0.0f);

  int num_joysticks = SDL_NumJoysticks();
  bool joystick_control = num_joysticks > 0;
  if (joystick_control) {
    std::cout << "found " << num_joysticks << " joysticks\n";
    SDL_JoystickEventState(SDL_ENABLE);
    SDL_Joystick* sdl_joystick = SDL_JoystickOpen(0);
    joystick.num_axis = SDL_JoystickNumAxes(sdl_joystick);
    joystick.num_hats = SDL_JoystickNumHats(sdl_joystick);
    joystick.num_buttons = SDL_JoystickNumButtons(sdl_joystick);
    printf("found %d buttons, %d axis\n", joystick.num_buttons, joystick.num_axis);
  }

  gfx::Renderer renderer(screen.x, screen.y);
  PostFX postfx(screen.x, screen.y, options.msaa);

  // shared lighting / atmosphere state (see gfx::Environment and shaders/common.glsl)
  gfx::Environment environment;
  float sun_elevation = options.sun_elevation, sun_azimuth = options.sun_azimuth;
  environment.sun_direction = atmosphere::sun_direction(sun_elevation, sun_azimuth);
  environment.cloud_coverage = options.clouds;
  renderer.environment = &environment;

  // higher resolution version of the original aircraft texture, decoded to linear space, anisotropic filtering
  gfx::gl::TextureParams params = {.flip_vertically = true, .texture_mag_filter = GL_LINEAR, .srgb = true};
  auto tex = make_shared<gfx::gl::Texture>("assets/textures/f16_large.jpg", params);
  auto texture = make_shared<gfx::Phong>(tex);
  // per-part material ids (airframe, canopy, cockpit, pilot) for the aircraft shader
  auto obj = gfx::load_obj_with_material_ids("assets/models/falcon.obj");

  gfx::Object3D scene;

  gfx::Light sun(gfx::Light::DIRECTIONAL, glm::vec3(1.0f));
  sun.set_position(environment.sun_direction);
  sun.cast_shadow = true;  // aircraft self shadowing (+ its shadow on the ground when flying low)
  sun.shadow_extent = 11.0f;
  scene.add(&sun);

  // physically based sky (drawn first, behind everything)
  atmosphere::Sky sky;
  scene.add(&sky);

#if SKYBOX
  const std::string skybox_path = "assets/textures/skybox/1/";
  gfx::Skybox skybox({
      skybox_path + "right.jpg",
      skybox_path + "left.jpg",
      skybox_path + "top.jpg",
      skybox_path + "bottom.jpg",
      skybox_path + "front.jpg",
      skybox_path + "back.jpg",
  });
  skybox.set_scale(glm::vec3(3.0f));
  skybox.visible = false;  // debug builds (LEGACY_VISUALS) can show the original photo skybox with 'V'
  scene.add(&skybox);
#endif

#if CLIPMAP
  Clipmap clipmap;
  scene.add(&clipmap);
#endif
#if 0
  int width, height, channels;
  const std::string heightmap_path = "assets/textures/terrain/1/heightmap.png";
  uint8_t* data                    = gfx::gl::Texture::load_image(heightmap_path, &width, &height, &channels, 0);
  phi::Heightmap terrain_collider(data, width, height, channels);
#endif

  std::vector<GameObject*> objects;

  glm::vec3 initial_position = options.spawn;

#if (FLIGHTMODEL == CESSNA)
  constexpr float speed = phi::units::meter_per_second(200.0f /* km/h */);

  // airplane mass
  const float mass = 1000.0f;

  // engine
  const float rpm = 2400.0f;
  const float horsepower = 160.0f;
  const float prop_diameter = 1.9f;

  // main wing
  const float total_wing_area = 16.17f;
  const float total_wing_span = 11.00f;
  const float main_wing_span = total_wing_span / 2;
  const float main_wing_area = total_wing_area / 2;
  const float main_wing_chord = main_wing_area / main_wing_span;

  // aileron
  const float aileron_area = 1.70f;
  const float aileron_span = 1.26f;
  const auto aileron_offset = glm::vec3(-main_wing_chord * 0.75f, 0.0f, 0.0f);

  // horizontal tail
  const float elevator_area = 1.35f;
  const float h_tail_area = 2.0f + elevator_area;
  const float h_tail_span = 2.0f;
  const float h_tail_chord = h_tail_area / h_tail_span;

  // vertical tail
  const float v_tail_area = 2.04f;  // modified
  const float v_tail_span = 2.04f;
  const float v_tail_chord = v_tail_area / v_tail_span;

  const float wing_offset = -0.2f;
  const float tail_offset = -4.6f;

  std::cout << "aileron_offset = " << aileron_offset << std::endl;

  // design coordinates go from the back forwards
  std::vector<phi::inertia::Element> mass_elements = {
#if 0
    {.size = {main_wing_chord, 0.10f, main_wing_span}, .position = {5.0f, 0.5f, -2.7f}},  // left wing
    {.size = {main_wing_chord, 0.10f, main_wing_span}, .position = {5.0f, 0.5f, +2.7f}},  // right wing
    {.size = {h_tail_chord, 0.10f, h_tail_span}, .position = {0.0f, 0.0f, 0.0f}},         // horizontal tail
    {.size = {v_tail_chord, v_tail_span, 0.1f}, .position = {0.0f, 1.0f, 0.0f}},          // vertical tail
    {.size = {5.0f, 1.0f, 1.0f}, .position = {6.5f, 0.0f, 0.0f}},                         // fuselage
#else
    phi::inertia::cube({wing_offset, 0.5f, -2.7f}, {main_wing_chord, 0.10f, main_wing_span}),  // left wing
    phi::inertia::cube({wing_offset, 0.5f, +2.7f}, {main_wing_chord, 0.10f, main_wing_area}),  // right wing
    phi::inertia::cube({tail_offset, -0.1f, 0.0f}, {h_tail_chord, 0.10f, h_tail_span}),        // elevator
    phi::inertia::cube({tail_offset, 0.0f, 0.0f}, {v_tail_chord, v_tail_span, 0.10f}),         // rudder
    phi::inertia::cube({0.0f, 0.0f, 0.0f}, {8.0f, 2.0f, 1.0f}),                                // fuselage
#endif
  };

  // individual element mass is proportional to volume
  glm::vec3 center_of_gravity;
  phi::inertia::set_uniform_density(mass_elements, mass);
  std::cout << "cg = " << center_of_gravity << std::endl;

  // compute inertia tensor
  const auto inertia = phi::inertia::tensor(mass_elements, true, &center_of_gravity);
  std::cout << "inertia = " << inertia << std::endl;

  for (int i = 0; i < mass_elements.size(); i++) {
    auto& m = mass_elements[i];
    std::cout << "[Mass] m = " << m.mass << ", o = " << m.offset << ", p = " << m.position << std::endl;
  }

#if 0
  auto l_wing_pos = glm::vec3{wing_offset, 0.0f, -2.7f};
  auto r_wing_pos = glm::vec3{wing_offset, 0.0f, +2.7f};
  auto h_tail_pos = glm::vec3{tail_offset, -0.1f, 0.0f};
  auto v_tail_pos = glm::vec3{tail_offset, 0.5f, 0.0f};
#else
  auto l_wing_pos = mass_elements[0].offset;
  auto r_wing_pos = mass_elements[1].offset;
  auto h_tail_pos = mass_elements[2].offset;
  auto v_tail_pos = mass_elements[3].offset;
#endif

  const Airfoil NACA_0012(NACA_0012_data);
  const Airfoil NACA_2412(NACA_2412_data);

  std::vector<Wing> wings = {
      Wing(&NACA_2412, l_wing_pos, main_wing_area, main_wing_span, phi::UP, 0.10f),  // left wing
      Wing(&NACA_2412, r_wing_pos, main_wing_area, main_wing_span, phi::UP, 0.10f),  // right wing
      Wing(&NACA_0012, h_tail_pos, h_tail_area, h_tail_span, phi::UP, 0.25f),        // horizontal tail
      Wing(&NACA_0012, v_tail_pos, v_tail_area, v_tail_span, phi::RIGHT, 0.25f),     // vertical tail
  };

  Engine* engine = new PropellorEngine(horsepower, rpm, prop_diameter);
  const float boost_rated_thrust = 2500.0f;  // approximate static thrust of the propeller (N)

#elif (FLIGHTMODEL == FAST_JET)

  constexpr float speed = phi::units::meter_per_second(500.0f /* km/h */);

  const float mass = 10000.0f;
  const float thrust = 75000.0f;

  const float wing_offset = -1.0f;
  const float tail_offset = -6.6f;

  std::vector<phi::inertia::Element> masses = {
      phi::inertia::cube({wing_offset, 0.0f, -2.7f}, {6.96f, 0.10f, 3.50f}, mass * 0.25f),  // left wing
      phi::inertia::cube({wing_offset, 0.0f, +2.7f}, {6.96f, 0.10f, 3.50f}, mass * 0.25f),  // right wing
      phi::inertia::cube({tail_offset, -0.1f, 0.0f}, {6.54f, 0.10f, 2.70f}, mass * 0.1f),   // elevator
      phi::inertia::cube({tail_offset, 0.0f, 0.0f}, {5.31f, 3.10f, 0.10f}, mass * 0.1f),    // rudder
      phi::inertia::cube({0.0f, 0.0f, 0.0f}, {8.0f, 2.0f, 2.0f}, mass * 0.5f),              // fuselage
  };

  const auto inertia = phi::inertia::tensor(masses, true);

  const Airfoil NACA_0012(NACA_0012_data);
  const Airfoil NACA_2412(NACA_2412_data);
  const Airfoil NACA_64_206(NACA_64_206_data);

  std::vector<Wing> wings = {
      Wing({wing_offset, 0.0f, -2.7f}, 6.96f, 2.50f, &NACA_2412, phi::UP, 0.20f),    // left wing
      Wing({wing_offset, 0.0f, +2.7f}, 6.96f, 2.50f, &NACA_2412, phi::UP, 0.20f),    // right wing
      Wing({tail_offset, -0.1f, 0.0f}, 6.54f, 2.70f, &NACA_0012, phi::UP, 1.0f),     // elevator
      Wing({tail_offset, 0.0f, 0.0f}, 5.31f, 3.10f, &NACA_0012, phi::RIGHT, 0.15f),  // rudder
  };

  Engine* engine = new SimpleEngine(thrust);
  const float boost_rated_thrust = thrust;
#else
#error FLIGHTMODEL not defined
#endif

  std::vector<Airplane> rigid_bodies = {
      Airplane(mass, inertia, wings, {engine}, nullptr),
  };

  GameObject player = {
      .transform = AircraftMesh(obj, texture),
      .airplane = rigid_bodies[0],
  };

  player.airplane.position = initial_position;
  player.airplane.velocity = glm::vec3(speed, 0.0f, 0.0f);
  if (options.heading != 90.0f) {
    // start heading (the airplane model starts facing east; rotate it and its velocity about the vertical axis)
    auto q = glm::angleAxis(glm::radians(90.0f - options.heading), glm::vec3(0.0f, 1.0f, 0.0f));
    player.airplane.rotation = q * player.airplane.rotation;
    player.airplane.velocity = q * player.airplane.velocity;
  }
  scene.add(&player.transform);
  objects.push_back(&player);

  // Ring Challenge speed boost: an additional engine that produces exactly zero force unless a boost is active, so
  // Free Flight physics are unchanged (see challenge::BoostEngine)
  challenge::BoostEngine boost_engine(boost_rated_thrust);
  player.airplane.engines.push_back(&boost_engine);

  // engine exhaust (visual only, follows the aircraft)
  ExhaustPlume exhaust;
  const glm::vec3 nozzle_offset(-5.86f, -0.04f, 0.0125f);  // nozzle exit in model space (falcon.obj)
  scene.add(&exhaust);

  // Ring Challenge: course (rings checked against the terrain height field) + procedural ring renderer
  challenge::Challenge ring_challenge;
#if CLIPMAP
  ring_challenge.build([&](glm::vec2 xz) { return clipmap.get_terrain_height(xz); }, true);
#else
  ring_challenge.build({}, true);
#endif
  if (options.challenge) ring_challenge.toggle_mode();
  RingRenderer ring_renderer;
  ring_renderer.challenge = &ring_challenge;
  scene.add(&ring_renderer);

#if SHOW_MASS_ELEMENTS
  auto red_texture = make_shared<gfx::Phong>(glm::vec3(1.0f, 0.0f, 0.0f));

  for (int i = 0; i < mass_elements.size(); i++) {
    auto& mass = mass_elements[i];
    auto element = new gfx::Mesh(gfx::make_cube_geometry(1.0f), red_texture);
    element->set_position(mass.offset);
    element->set_scale(mass.size);
    player.transform.add(element);
  }
#endif

#if NPC_AIRCRAFT
  GameObject npc = {.transform = gfx::Mesh(model, texture),
                    .airplane = Airplane(mass, inertia, wings, engine),
                    .collider = collider::Sphere({0.0f, 0.0f, 0.0f}, 15.0f)};

  npc.airplane.position = position - glm::vec3(-100.0f, 0.0f, 10.0f);
  npc.airplane.velocity = glm::vec3(speed, 0.0f, 0.0f);
  scene.add(&npc.transform);
  objects.push_back(&npc);

  auto red = glm::vec3(1.0f, 0.0f, 0.0f);
  gfx::Billboard target_marker(make_shared<gfx::gl::Texture>("assets/textures/sprites/triangle.png"), red);
  target_marker.set_scale(glm::vec3(0.05f));
  target_marker.set_position({0.0f, 10.0f, 0.0f});
  target_marker.transform_flags = OBJ3D_TRANSFORM | OBJ3D_SCALE;
  npc.transform.add(&target_marker);
#endif

#if LEGACY_HUD_MARKERS
  float size = 0.1f;
  float projection_distance = 150.0f;
  glm::vec3 green(0.0f, 1.0f, 0.0f);
  gfx::Billboard cross(make_shared<gfx::gl::Texture>("assets/textures/sprites/cross.png"), green);
  cross.set_position(phi::FORWARD * projection_distance);
  cross.set_scale(glm::vec3(size));
  player.transform.add(&cross);

  gfx::Billboard fpm(make_shared<gfx::gl::Texture>("assets/textures/sprites/fpm.png"), green);
  fpm.set_scale(glm::vec3(size));
  player.transform.add(&fpm);
#endif

  gfx::Object3D camera_transform;
  camera_transform.set_position({-25.0f, 5, 0});
  camera_transform.set_rotation({0, glm::radians(-90.0f), 0.0f});
  player.transform.add(&camera_transform);

  const float base_fov = glm::radians(50.0f);
  float fov = base_fov;
  gfx::Camera camera(fov, (float)screen.x / (float)screen.y, 1.0f, 150000.0f);
#if SMOOTH_CAMERA
  camera.set_position(player.airplane.position);
  camera.set_rotation({0, glm::radians(-90.0f), 0.0f});
  scene.add(&camera);
#else
  camera_transform.add(&camera);
#endif

  gfx::OrbitController controller(30.0f);

  SDL_Event event;
  bool quit = false, paused = false, orbit = options.orbit;
  uint64_t last = 0, now = SDL_GetPerformanceCounter();
  phi::Seconds dt, timer = 0, log_timer = 0, flight_time = 0.0f, hud_timer = 0.0f;
  float fps = 0.0f;

  float alt{}, spd{}, ias{}, aoa{}, gee{};
  int thr{};

  if (options.throttle >= 0.0f) joystick.throttle = glm::clamp(options.throttle, 0.0f, 1.0f);

  // presentation state
  bool show_hud = true, show_help = false, fonts_dirty = true, first_frame = true;
  hud::Fonts fonts;
  hud::Renderer hud_renderer;
  std::string pending_screenshot;
  const char* status_text = nullptr;
  float status_timer = 0.0f;
  auto show_status = [&](const char* text) {
    status_text = text;
    status_timer = 2.0f;
  };
  const float cloud_levels[] = {0.0f, 0.25f, 0.45f, 0.7f};
  float exhaust_throttle = 0.0f, vertical_speed = 0.0f, last_altitude = player.airplane.position.y;
  float frame_ms = 0.0f, fps_accumulator = 0.0f, g_effect = 0.0f;
  int fps_frames = 0;
  std::vector<float> benchmark_frames;
  phi::Seconds real_time = 0.0f;
  float collect_flash = 0.0f;
  std::vector<std::pair<float, std::string>> scheduled_shots;  // (real time, file) for --capture
  float boost_started_sim = -1.0f, boost_started_real = 0.0f, boost_start_speed = 0.0f;
  float exit_at = -1.0f;

  auto on_resize = [&]() {
    SDL_GL_GetDrawableSize(window, &screen.x, &screen.y);
    screen = glm::max(screen, glm::ivec2(1));
    renderer.resize(screen.x, screen.y);
    postfx.resize(screen.x, screen.y);
    camera.set_aspect(static_cast<float>(screen.x) / static_cast<float>(screen.y));
    fonts_dirty = true;
  };
  auto toggle_fullscreen = [&]() {
    bool fs = SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_SetWindowFullscreen(window, fs ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    on_resize();
  };
  auto set_sun = [&]() {
    sun_elevation = glm::clamp(sun_elevation, 3.0f, 80.0f);
    environment.sun_direction = atmosphere::sun_direction(sun_elevation, sun_azimuth);
    sun.set_position(environment.sun_direction);
  };

  // background music: starts (2 s fade-in) once everything is loaded, loops forever; missing file = silent
  music::Player music;
  if (options.music) music.start("assets/music/background.mp3");
  // short procedural sound effects on their own mixer channels (never interrupt the music)
  sfx::Effects effects;
  effects.init();

  // F6: put the aircraft back at the start gate (default spawn, facing the first ring, 500 km/h, wings level)
  auto reset_to_start = [&]() {
    auto& rb = player.airplane;
    const glm::vec3 to_first = ring_challenge.rings[0].center - challenge::COURSE_START;
    const float heading = std::atan2(to_first.x, -to_first.z);  // radians, 0 = north
    const auto q = glm::angleAxis(glm::radians(90.0f) - heading, glm::vec3(0.0f, 1.0f, 0.0f));
    rb.position = challenge::COURSE_START;
    rb.rotation = q;
    rb.velocity = q * glm::vec3(phi::units::meter_per_second(500.0f), 0.0f, 0.0f);
    rb.angular_velocity = glm::vec3(0.0f);
    last_altitude = rb.position.y;
    vertical_speed = 0.0f;
    camera.set_position(rb.position + rb.up() * 4.5f - rb.forward() * 29.0f);
  };

  while (!quit) {
    // delta time in seconds
    last = now;
    now = SDL_GetPerformanceCounter();
    dt = static_cast<phi::Seconds>((now - last) / static_cast<phi::Seconds>(SDL_GetPerformanceFrequency()));
    flight_time += dt;
    real_time += dt;

    // frame statistics (averaged over half a second; the physics step below still uses the clamped dt)
    fps_accumulator += dt;
    fps_frames++;
    if (fps_accumulator >= 0.5f) {
      fps = fps_frames / fps_accumulator;
      frame_ms = 1000.0f * fps_accumulator / fps_frames;
      fps_accumulator = 0.0f;
      fps_frames = 0;
    }
    if (options.benchmark > 0.0f && real_time > 3.0f && !first_frame) benchmark_frames.push_back(dt * 1000.0f);

    dt = std::min(dt, 0.02f);

    if ((timer += dt) >= 1.0f) {
      timer = 0.0f;
    }

    while (SDL_PollEvent(&event) != 0) {
      ImGui_ImplSDL2_ProcessEvent(&event);
      switch (event.type) {
        case SDL_QUIT: {
          quit = true;
          break;
        }
        case SDL_WINDOWEVENT: {
          if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || event.window.event == SDL_WINDOWEVENT_RESIZED)
            on_resize();
          break;
        }
        case SDL_MOUSEMOTION: {
          // (automated screenshot / benchmark runs ignore the mouse so that they are reproducible)
          if (options.screenshot.empty() && options.benchmark <= 0.0f)
            controller.move_mouse(static_cast<float>(event.motion.xrel), static_cast<float>(event.motion.yrel));
          break;
        }
        case SDL_KEYDOWN: {
          switch (event.key.keysym.sym) {
            case SDLK_ESCAPE: {
              quit = true;
              break;
            }
            case SDLK_p:
              paused = !paused;
              break;

            case SDLK_o:
              orbit = !orbit;
              break;

            case SDLK_i:
#if CLIPMAP
              clipmap.wireframe = !clipmap.wireframe;
#endif
              break;

            // ---- display options (visual only) ----
            case SDLK_F1:
              show_help = !show_help;
              break;

            // ---- music (F2 / F3 / F4 are not used by anything else; Alt+F4 is left to the OS to close) ----
            case SDLK_F2:
              if (event.key.repeat) break;
              music.toggle_mute();
              show_status(music.status());
              break;
            case SDLK_F3:
              music.change_volume(-music::Player::volume_step);
              show_status(music.status());
              break;
            case SDLK_F4:
              if (event.key.keysym.mod & KMOD_ALT) break;
              music.change_volume(music::Player::volume_step);
              show_status(music.status());
              break;

            // ---- Ring Challenge (F5 / F6 are not used by anything else) ----
            case SDLK_F5:
              if (event.key.repeat) break;
              ring_challenge.toggle_mode();
              boost_started_sim = -1.0f;
              show_status(ring_challenge.enabled() ? "RING CHALLENGE  -  FLY THROUGH THE RINGS" : "FREE FLIGHT");
              std::printf("challenge: mode %s (music at %.2f s, loops %d)\n",
                          ring_challenge.enabled() ? "RING CHALLENGE" : "FREE FLIGHT", music.position_seconds(),
                          music.loops());
              break;
            case SDLK_F6:
              if (event.key.repeat) break;
              if (!ring_challenge.enabled()) ring_challenge.toggle_mode();
              ring_challenge.restart();
              reset_to_start();
              boost_started_sim = -1.0f;
              show_status("RING CHALLENGE RESTARTED");
              std::printf("challenge: restarted from the start gate (music at %.2f s, loops %d)\n",
                          music.position_seconds(), music.loops());
              break;

            case SDLK_F11:
              toggle_fullscreen();
              break;
            case SDLK_RETURN:
              if (event.key.keysym.mod & KMOD_ALT) toggle_fullscreen();
              break;
            case SDLK_h:
              show_hud = !show_hud;
              break;
#if LEGACY_VISUALS
            case SDLK_b:  // debug: compare with post-processing off
              postfx.settings.enabled = !postfx.settings.enabled;
              show_status(postfx.settings.enabled ? "POST-PROCESSING ON" : "POST-PROCESSING OFF");
              break;
#endif
            case SDLK_c: {
              int i = 0;
              while (i < 4 && cloud_levels[i] < environment.cloud_coverage - 0.01f) i++;
              environment.cloud_coverage = cloud_levels[(i + 1) % 4];
              const char* names[] = {"CLOUDS: CLEAR", "CLOUDS: FEW", "CLOUDS: SCATTERED", "CLOUDS: BROKEN"};
              show_status(names[(i + 1) % 4]);
              break;
            }
            case SDLK_LEFTBRACKET:
              sun_elevation -= 5.0f;
              set_sun();
              show_status("SUN LOWER");
              break;
            case SDLK_RIGHTBRACKET:
              sun_elevation += 5.0f;
              set_sun();
              show_status("SUN HIGHER");
              break;
#if SKYBOX
            case SDLK_v:
              skybox.visible = !skybox.visible;
              sky.visible = !skybox.visible;
              show_status(skybox.visible ? "CLASSIC SKYBOX" : "ATMOSPHERIC SKY");
              break;
#endif
            case SDLK_F12: {
              std::filesystem::create_directories("screenshots");
              char name[64];
              std::time_t t = std::time(nullptr);
              std::tm local{};
#ifdef _WIN32
              localtime_s(&local, &t);
#else
              localtime_r(&t, &local);
#endif
              std::strftime(name, sizeof(name), "screenshots/flightsim_%Y%m%d_%H%M%S.bmp", &local);
              pending_screenshot = name;
              break;
            }

            default:
              break;
          }
          break;
        }
        case SDL_JOYAXISMOTION: {
          if ((event.jaxis.value < -3200) || (event.jaxis.value > 3200)) {
            uint8_t axis = event.jaxis.axis;
            int16_t value = event.jaxis.value;
            switch (axis) {
              case 0:
                joystick.aileron = std::pow(Joystick::scale(value), 3.0f);
                break;
              case 1:
                joystick.elevator = std::pow(Joystick::scale(value), 3.0f);
                break;

              case 2:
                joystick.throttle = (Joystick::scale(value) + 1.0f) / 2.0f;
                break;

              case 3:
                // ?
                break;

              case 4:
                joystick.rudder = std::pow(Joystick::scale(value), 3.0f);
                break;

              default:
                break;
            }
          }
          break;
        }
        case SDL_MOUSEWHEEL: {
          if (event.wheel.y > 0) {
            controller.radius *= 1.1f;
          } else if (event.wheel.y < 0) {
            controller.radius *= 0.9f;
          }
          controller.radius = glm::clamp(controller.radius, 8.0f, 2000.0f);
          break;
        }
      }
    }

    // HUD fonts depend on the window height; the atlas is rebuilt outside of an ImGui frame
    if (fonts_dirty) {
      fonts = hud::build_fonts(static_cast<float>(screen.y));
      if (!first_frame) {
        ImGui_ImplOpenGL3_DestroyFontsTexture();
        ImGui_ImplOpenGL3_CreateFontsTexture();
      }
      fonts_dirty = false;
    }

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();

    ImGuiWindowFlags window_flags = 0;
    window_flags |= ImGuiWindowFlags_NoTitleBar;
    window_flags |= ImGuiWindowFlags_NoMove;
    window_flags |= ImGuiWindowFlags_NoResize;

    if ((hud_timer += dt) > 0.1f) {
      hud_timer = 0.0f;
      alt = player.airplane.get_altitude();
      spd = phi::units::kilometer_per_hour(player.airplane.get_speed());
      ias = phi::units::kilometer_per_hour(player.airplane.get_ias());
      thr = player.airplane.throttle;
      gee = player.airplane.get_g();
      aoa = player.airplane.get_aoa();
    }

#if CLASSIC_HUD
    ImGui::SetNextWindowPos(ImVec2(10, 10));
    ImGui::SetNextWindowSize(ImVec2(145, 160));
    ImGui::SetNextWindowBgAlpha(0.35f);
    ImGui::Begin("Flightsim", nullptr, window_flags);
    ImGui::Text("ALT:   %.1f m", alt);
    ImGui::Text("SPD:   %.1f km/h", spd);
    ImGui::Text("IAS:   %.1f km/h", ias);
    ImGui::Text("THR:   %.1f %%", player.airplane.throttle * 100.0f);
    ImGui::Text("G:     %.1f", gee);
    ImGui::Text("AoA:   %.2f", aoa);
    ImGui::Text("Trim:  %.2f", player.airplane.joystick.w);
    ImGui::Text("FPS:   %.1f", fps);
    ImGui::End();
#endif

#if DEBUG_INFO
    auto angular_velocity = glm::degrees(player.airplane.angular_velocity);
    auto attitude = glm::degrees(player.airplane.get_euler_angles());

    ImVec2 size(140, 140);
    ImGui::SetNextWindowPos(ImVec2(RESOLUTION.x - size.y - 10.0f, RESOLUTION.y - size.y - 10.0f));
    ImGui::SetNextWindowSize(size);
    ImGui::SetNextWindowBgAlpha(0.35f);
    ImGui::Begin("Debug", nullptr, window_flags);
    ImGui::Text("Time:       %.1f", flight_time);
    ImGui::Text("Roll Rate:  %.1f", angular_velocity.x);
    ImGui::Text("Yaw Rate:   %.1f", angular_velocity.y);
    ImGui::Text("Pitch Rate: %.1f", angular_velocity.z);
    ImGui::Text("Roll:       %.1f", attitude.x);
    ImGui::Text("Yaw:        %.1f", attitude.y);
    ImGui::Text("Pitch:      %.1f", attitude.z);
    ImGui::End();
#endif

    get_keyboard_state(joystick, dt);

    // --autopilot (testing only): the test pilot replaces the keyboard, through the same stick inputs
    if (options.autopilot && ring_challenge.enabled()) {
      challenge::Ring target;
      if (const auto* ring = ring_challenge.active_ring())
        target = *ring;
      else {  // course complete: keep flying straight ahead
        target = ring_challenge.rings.back();
        target.center += target.normal * 20000.0f;
      }
      const auto in = challenge::autopilot(player.airplane, target, options.autopilot_speed);
      joystick.aileron = in.aileron;
      joystick.elevator = in.elevator;
      joystick.rudder = in.rudder;
      joystick.throttle = in.throttle;
    }

    player.airplane.joystick = glm::vec4(joystick.aileron, joystick.rudder, joystick.elevator, joystick.trim);
#if USE_PID
    {
      float max_av = 45.0f;  // deg/s
      float target_av = max_av * joystick.elevator;
      float current_av = glm::degrees(player.airplane.angular_velocity.z);
      player.airplane.joystick.z = pitch_control_pid.calculate(current_av, target_av, dt);
    }
#endif
    player.airplane.throttle = joystick.throttle;

#if NPC_AIRCRAFT
    target_marker.visible = glm::length(camera.get_world_position() - npc.airplane.position) > 500.0f;
    // fly_towards(npc.airplane, player.airplane.position);
#endif

    const glm::vec3 position_before_step = player.airplane.position;
    boost_engine.level = ring_challenge.boost.level;  // 0 outside the challenge -> no extra force

    if (!paused) {
      phi::step_physics(rigid_bodies, dt);

      for (auto obj : objects) {
        obj->update(dt);
      }
    }

    // ---- Ring Challenge: ring plane crossing between the previous and the current position, boost timer ----
    {
      const auto ev = ring_challenge.update(position_before_step, player.airplane.position, paused ? 0.0f : dt);
      const float speed_kmh = phi::units::kilometer_per_hour(player.airplane.get_speed());
      if (ev.collected) {
        collect_flash = 1.0f;
        effects.checkpoint();
        effects.boost();
        std::printf(
            "challenge: checkpoint %d / %d collected at sim %.2f s (real %.2f s), %.1f m from the centre, "
            "%.0f km/h, score %d\n",
            ev.index + 1, ring_challenge.count(), ring_challenge.time, real_time, ev.radial, speed_kmh,
            ring_challenge.score);
        boost_started_sim = ring_challenge.time;
        boost_started_real = real_time;
        boost_start_speed = speed_kmh;
        if (!options.capture_dir.empty()) {
          char name[64];
          std::snprintf(name, sizeof(name), "/ring_%02d_pass.bmp", ev.index + 1);
          scheduled_shots.push_back({real_time + 0.15f, options.capture_dir + name});
          std::snprintf(name, sizeof(name), "/ring_%02d_boost.bmp", ev.index + 1);
          scheduled_shots.push_back({real_time + 1.2f, options.capture_dir + name});
        }
        if (ev.completed) {
          effects.complete();
          const float course = ring_challenge.completed_at - ring_challenge.started_at;
          std::printf("challenge: FLIGHT CHALLENGE COMPLETE, score %d, %.1f s\n", ring_challenge.score, course);
          if (!options.capture_dir.empty())
            scheduled_shots.push_back({real_time + 2.0f, options.capture_dir + "/challenge_complete.bmp"});
          if (options.exit_on_complete) exit_at = real_time + 4.0f;
        }
      }
      if (boost_started_sim >= 0.0f && !ring_challenge.boost.active()) {
        std::printf(
            "challenge: boost window ended after %.3f s sim / %.3f s real (%.0f FPS), speed %.0f -> %.0f km/h\n",
            ring_challenge.time - boost_started_sim, real_time - boost_started_real, fps, boost_start_speed, speed_kmh);
        boost_started_sim = -1.0f;
      }
      collect_flash = std::max(0.0f, collect_flash - dt / 1.6f);
      // --capture: one approach shot per ring, ~450 m before it
      if (!options.capture_dir.empty() && ring_challenge.active_ring()) {
        static int approach_shot = -1;
        const auto* ring = ring_challenge.active_ring();
        if (approach_shot != ring_challenge.active && glm::length(ring->center - player.airplane.position) < 450.0f) {
          approach_shot = ring_challenge.active;
          char name[64];
          std::snprintf(name, sizeof(name), "/ring_%02d_approach.bmp", ring_challenge.active + 1);
          scheduled_shots.push_back({real_time, options.capture_dir + name});
        }
      }
    }

#if LEGACY_HUD_MARKERS
    fpm.set_position(glm::normalize(player.airplane.get_body_velocity()) * projection_distance);
#endif

    // camera_transform is a child of the aircraft; make sure its world transform is current before following it
    scene.update_world_matrix(false);

    if (orbit) {
      controller.update(camera, player.airplane.position, dt);
#if LEGACY_HUD_MARKERS
      cross.visible = fpm.visible = false;
#endif
    } else if (!paused) {
#if SMOOTH_CAMERA
      // Same chase camera as before (it trails the aircraft along its flight path, ~29 m behind), but with
      // frame-rate independent exponential smoothing, so it behaves identically at 60 or 900 FPS.
      auto& rb = player.airplane;
      const float k_position = 1.0f - std::exp(-dt * 0.035f * rb.get_speed());
      const float k_rotation = 1.0f - std::exp(-dt * 5.0f);
      glm::vec3 position = glm::mix(camera.get_position(), rb.position + rb.up() * 4.5f, k_position);
#if CLIPMAP
      // keep the camera above the ground when flying low
      position.y = std::max(position.y, clipmap.get_terrain_height({position.x, position.z}) + 3.0f);
#endif
      camera.set_position(position);
      camera.set_rotation_quat(
          glm::slerp(camera.get_rotation_quat(), camera_transform.get_world_rotation_quat(), k_rotation));
#else
      camera.set_transform(glm::vec3(0.0f), glm::vec3(0.0f));
#endif
#if LEGACY_HUD_MARKERS
      cross.visible = fpm.visible = true;
#endif
    }

    // subtle speed dependent field of view (wider at high speed, smoothed)
    {
      const float speed_kmh = phi::units::kilometer_per_hour(player.airplane.get_speed());
      // + a small kick while the Ring Challenge boost is active (smoothed by the same filter below)
      const float target = base_fov + glm::radians(8.0f) * glm::smoothstep(400.0f, 1400.0f, speed_kmh) +
                           glm::radians(6.0f) * ring_challenge.boost.level;
      fov += (target - fov) * (1.0f - std::exp(-dt * 2.0f));
      camera.set_fov(fov);
    }

    // ---- visual state that follows the simulation ----
    environment.time = flight_time;
    exhaust_throttle += (player.airplane.throttle - exhaust_throttle) * (1.0f - std::exp(-dt * 3.0f));  // spool lag
    exhaust.throttle = exhaust_throttle;
    exhaust.boost = ring_challenge.boost.level;
    exhaust.set_position(player.airplane.position + player.airplane.rotation * nozzle_offset);
    exhaust.set_rotation_quat(player.airplane.rotation);
    environment.exhaust_position =
        player.airplane.position + player.airplane.rotation * (nozzle_offset - glm::vec3(1.2f, 0, 0));
    environment.exhaust_color =
        glm::vec3(1.0f, 0.45f, 0.15f) * (exhaust_throttle * 1.5f + exhaust.afterburner() * 5.0f);

    sun.shadow_target = player.airplane.position;
    sky.update(camera.get_world_position(), environment);
#if CLIPMAP
    clipmap.update_sun(environment.sun_direction);
#endif

    g_effect +=
        (0.55f * glm::smoothstep(5.5f, 9.0f, player.airplane.get_g()) - g_effect) * (1.0f - std::exp(-dt * 3.0f));
    postfx.settings.g_effect = g_effect;

    // ---- render: HDR scene -> post-processing -> window ----
    renderer.render(camera, scene, postfx.scene_framebuffer());
    postfx.apply();

    // ---- HUD ----
    if (paused == false && dt > 0.0f) {
      float vs = (player.airplane.position.y - last_altitude) / dt;
      vertical_speed += (vs - vertical_speed) * (1.0f - std::exp(-dt * 4.0f));
      last_altitude = player.airplane.position.y;
    }
    status_timer = std::max(0.0f, status_timer - dt);

    if (show_hud) {
      hud::Data data;
      auto& rb = player.airplane;
      data.altitude = rb.get_altitude();
      data.speed = phi::units::kilometer_per_hour(rb.get_speed());
      data.ias = phi::units::kilometer_per_hour(rb.get_ias());
      data.throttle = rb.throttle;
      data.g = gee;
      data.aoa = aoa;
      data.trim = rb.joystick.w;
      data.fps = fps;
      data.frame_ms = frame_ms;
      data.mach = rb.get_mach();
      data.vertical_speed = vertical_speed;
      const glm::vec3 forward = rb.forward();
      data.heading = std::fmod(glm::degrees(std::atan2(forward.x, -forward.z)) + 360.0f, 360.0f);
      data.paused = paused;
      data.orbit = orbit;
      data.show_help = show_help;
      data.status = status_text;
      data.status_alpha = std::min(status_timer, 1.0f);
      data.view_projection = camera.get_projection_matrix() * camera.get_view_matrix();
      data.camera_position = camera.get_world_position();
      data.aircraft_position = rb.position;
      data.aircraft_forward = forward;
      data.velocity_direction = glm::length(rb.velocity) > 1e-3f ? glm::normalize(rb.velocity) : forward;
      if (ring_challenge.enabled()) {
        auto& c = data.challenge;
        c.enabled = true;
        c.complete = ring_challenge.complete();
        c.collected = ring_challenge.active;
        c.count = ring_challenge.count();
        c.score = ring_challenge.score;
        if (const auto* ring = ring_challenge.active_ring()) {
          c.target = ring->center;
          c.target_radius = ring->opening_radius();
          c.distance = glm::length(ring->center - rb.position);
        }
        c.boost_active = ring_challenge.boost.active();
        c.boost_level = ring_challenge.boost.level;
        c.boost_remaining = ring_challenge.boost.remaining_fraction();
        c.collect_flash = collect_flash;
        c.complete_seconds = c.complete ? ring_challenge.time - ring_challenge.completed_at : 0.0f;
        c.course_seconds = c.complete ? ring_challenge.completed_at - ring_challenge.started_at : 0.0f;
      }
      hud_renderer.draw(data, fonts, ImVec2(static_cast<float>(screen.x), static_cast<float>(screen.y)));
    }

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    for (auto it = scheduled_shots.begin(); it != scheduled_shots.end(); ++it) {
      if (real_time >= it->first && pending_screenshot.empty()) {
        std::filesystem::create_directories(options.capture_dir);
        if (save_screenshot(it->second, screen.x, screen.y)) std::cout << "saved " << it->second << std::endl;
        scheduled_shots.erase(it);
        break;
      }
    }
    if (exit_at > 0.0f && real_time >= exit_at && scheduled_shots.empty()) quit = true;

    if (!pending_screenshot.empty()) {
      if (save_screenshot(pending_screenshot, screen.x, screen.y))
        std::cout << "saved " << pending_screenshot << std::endl;
      show_status("SCREENSHOT SAVED");
      pending_screenshot.clear();
    }
    if (!options.screenshot.empty() && real_time >= options.screenshot_delay) {
      save_screenshot(options.screenshot, screen.x, screen.y);
      std::cout << "saved " << options.screenshot << std::endl;
      quit = true;
    }
    if (options.benchmark > 0.0f && real_time >= options.benchmark + 3.0f) {
      std::vector<float> sorted = benchmark_frames;
      std::sort(sorted.begin(), sorted.end());
      double sum = 0.0;
      for (float f : sorted) sum += f;
      const double avg = sorted.empty() ? 0.0 : sum / sorted.size();
      const float p99 = sorted.empty() ? 0.0f : sorted[static_cast<size_t>(sorted.size() * 0.99)];
      std::printf("BENCHMARK %dx%d msaa=%d frames=%zu avg_fps=%.1f avg_ms=%.2f p99_ms=%.2f (1%% low fps=%.1f)\n",
                  screen.x, screen.y, postfx.samples(), sorted.size(), 1000.0 / avg, avg, p99, 1000.0f / p99);
      std::fflush(stdout);
      quit = true;
    }

    SDL_GL_SwapWindow(window);
    first_frame = false;
    music.update();

    if (options.fps_limit > 0.0f) {  // testing: hold each frame for at least 1 / N seconds
      const double frequency = static_cast<double>(SDL_GetPerformanceFrequency());
      const double target = 1.0 / options.fps_limit;
      while ((SDL_GetPerformanceCounter() - now) / frequency < target) {
        const double left = target - (SDL_GetPerformanceCounter() - now) / frequency;
        if (left > 0.002)
          std::this_thread::sleep_for(std::chrono::microseconds(static_cast<long long>((left - 0.0015) * 1e6)));
      }
    }
  }
  effects.shutdown();  // before the music player closes the audio device
  music.shutdown();
  return 0;
}

inline float move(float value, float factor, float dt) { return glm::clamp(value - factor * dt, -1.0f, 1.0f); }

inline float center(float value, float factor, float dt)
{
  return (value >= 0) ? glm::clamp(value - factor * dt, 0.0f, 1.0f) : glm::clamp(value + factor * dt, -1.0f, 0.0f);
}

void get_keyboard_state(Joystick& joystick, phi::Seconds dt)
{
  const glm::vec3 factor = {3.0f, 0.5f, 1.0f};  // roll, yaw, pitch
  const uint8_t* key_states = SDL_GetKeyboardState(NULL);

  if (key_states[SDL_SCANCODE_A] || key_states[SDL_SCANCODE_LEFT]) {
    joystick.aileron = move(joystick.aileron, +factor.x, dt);
  } else if (key_states[SDL_SCANCODE_D] || key_states[SDL_SCANCODE_RIGHT]) {
    joystick.aileron = move(joystick.aileron, -factor.x, dt);
  } else if (joystick.num_axis <= 0) {
    joystick.aileron = center(joystick.aileron, factor.x, dt);
  }

  if (key_states[SDL_SCANCODE_W] || key_states[SDL_SCANCODE_UP]) {
    joystick.elevator = move(joystick.elevator, +factor.z, dt);
  } else if (key_states[SDL_SCANCODE_S] || key_states[SDL_SCANCODE_DOWN]) {
    joystick.elevator = move(joystick.elevator, -factor.z, dt);
  } else if (joystick.num_axis <= 0) {
    joystick.elevator = center(joystick.elevator, factor.z * 3.0f, dt);
  }

  if (key_states[SDL_SCANCODE_E]) {
    joystick.rudder = move(joystick.rudder, -factor.x, dt);
  } else if (key_states[SDL_SCANCODE_Q]) {
    joystick.rudder = move(joystick.rudder, +factor.x, dt);
  } else if (joystick.num_axis <= 0) {
    joystick.rudder = center(joystick.rudder, factor.z, dt);
  }

  const float throttle_speed = 0.002f;

  if (key_states[SDL_SCANCODE_J]) {
    joystick.throttle = glm::clamp(joystick.throttle - throttle_speed, 0.0f, 1.0f);
  } else if (key_states[SDL_SCANCODE_K]) {
    joystick.throttle = glm::clamp(joystick.throttle + throttle_speed, 0.0f, 1.0f);
  }

  const float trim_speed = 0.002f;
  if (key_states[SDL_SCANCODE_N]) {
    joystick.trim = glm::clamp(joystick.trim - trim_speed, -1.0f, 1.0f);
  } else if (key_states[SDL_SCANCODE_M]) {
    joystick.trim = glm::clamp(joystick.trim + trim_speed, -1.0f, 1.0f);
  }
}
