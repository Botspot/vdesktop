//Some desktops can only draw on a real monitor, and vdesktop has none for them. This gives them one that is really a window on the host.
//vdesktop loads this into every wayland session of the guest. It does nothing until a program asks for the seat, which means: the screen, mouse and keyboard of a real computer.
//Desktops that can open a window by themselves never do that. Then these functions replace the ones of libseat, libinput, libudev and libdrm, and talk to the host with the wayland protocol.
//Without a GPU, the desktop draws with the CPU, like on a virtual machine: into "dumb buffers", which are ordinary memory here.
//Limits: needs atomic modesetting, and a program that uses the shared libraries. One screen, no touch, and the mouse only reports where it is.
//Programs that use the monitor without a session, like Kodi and the start menu of game consoles, just open its device file. They get the same if VDESKTOP_NO_SEAT is set, which vdesktop does for systems without a login manager.
//Uses no header files of those libraries, so nobody has to install them.
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <drm/drm.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_mode.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/timerfd.h>
#include <sys/un.h>
#include <sys/wait.h>

#define HOST "/run/vdesktop/wayland.sock"
#define X11_HOST "/run/vdesktop/host-x11.sock" //window-frame, which understands the few messages that are used here
#define CARD "/dev/dri/card0"
#define REAL(name) ({ static __typeof__(&name) real; if (!real) real = find_real(#name); real; })
#define LENGTH(array) (sizeof(array) / sizeof(*array))

static void *find_real(const char *name) { //the function that this file replaces
  void *function = dlsym(RTLD_NEXT, name);
  if (function) //not if a plugin of the program has loaded the library, like the graphics driver does
    return function;
  static void *(*open_library)(const char *, int); //not the one of this file
  if (!open_library)
    open_library = dlsym(RTLD_NEXT, "dlopen");
  void *library = open_library(!strncmp(name, "drm", 3) ? "libdrm.so.2" : !strncmp(name, "gbm", 3) ? "libgbm.so.1" : !strncmp(name, "g_udev", 6) ? "libgudev-1.0.so.0"
    : name[0] == 'g' ? "libgio-2.0.so.0" : name[0] == 'l' ? "libinput.so.10" : "libudev.so.1", RTLD_LAZY);
  return library ? dlsym(library, name) : NULL;
}

//gnome reads the mouse in another thread than the one that shows pictures
static pthread_mutex_t mutex = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
static void unlock(int *locked) { (void)locked; pthread_mutex_unlock(&mutex); }
#define LOCK __attribute__((cleanup(unlock), unused)) int locked = pthread_mutex_lock(&mutex);

static int active;          //does this program have the seat?
static int host = -1;       //connection to the wayland compositor of the host
static int gpu = -1;        //the real graphics device. It can draw, but has no screen
static int software;        //there is no GPU. /dev/null pretends to be one, because the graphics driver and gnome want to see a real device
static int memory = -1;     //and this holds the pictures
static char gpu_path[32];
static int screen = -1;     //what the desktop gets instead: becomes readable when the host has news
static int timer = -1;      //the host stops asking for new pictures if the window is hidden, but a monitor never stops
static int input_ready = -1, hotplug_ready = -1, seat_ready = -1;
static int width = 1280, height = 800;

#define MEMORY (1u << 30)
static struct dumb {struct dumb *next; uint32_t handle; uint64_t offset, size;} *dumbs; //pictures without a GPU, sorted by offset

static uint64_t now_usec(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return now.tv_sec * 1000000ull + now.tv_nsec / 1000;
}

static int no_seat(void) { //is this a system where programs open the monitor by themselves?
  static int result = -1;
  return result < 0 ? result = !!getenv("VDESKTOP_NO_SEAT") : result;
}

static void set_ready(int fd, int ready) {
  uint64_t value = 1;
  if (ready ? write(fd, &value, 8) : read(fd, &value, 8)) {}
}

//wayland: every message is the number of an object, the length and number of the message, and arguments
enum {DISPLAY = 1, REGISTRY, COMPOSITOR, DMABUF, SEAT, SHELL, SURFACE, SHELL_SURFACE, WINDOW, SHM, POOL, VIEWPORTER, VIEWPORT, DECORATIONS, DECORATION, FIRST_FREE};
static uint32_t next_id = FIRST_FREE, *free_ids, free_count, sync_id, frame_id, configured, pointer, keyboard, can_scale, can_decorate;

static uint32_t new_id(void) {
  return free_count ? free_ids[--free_count] : next_id++;
}

static void send_host(uint32_t object, uint32_t opcode, const uint32_t *arguments, int count, int fd) {
  uint32_t message[64] = {object, (8 + count * 4) << 16 | opcode};
  memcpy(message + 2, arguments, count * 4);
  char control[CMSG_SPACE(sizeof(int))] = {0};
  struct iovec part = {message, 8 + count * 4};
  struct msghdr header = {.msg_iov = &part, .msg_iovlen = 1};
  if (fd >= 0) {
    header.msg_control = control;
    header.msg_controllen = sizeof(control);
    struct cmsghdr *c = CMSG_FIRSTHDR(&header);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(c), &fd, sizeof(int));
  }
  while (part.iov_len) {
    ssize_t sent = sendmsg(host, &header, MSG_NOSIGNAL);
    if (sent < 0 && (errno == EAGAIN || errno == EINTR)) {
      poll(&(struct pollfd){.fd = host, .events = POLLOUT}, 1, 1000);
      continue;
    }
    if (sent < 0)
      return;
    part.iov_base = (char *)part.iov_base + sent;
    part.iov_len -= sent;
    header.msg_control = NULL;
    header.msg_controllen = 0;
  }
}
#define SEND(object, opcode, ...) send_host(object, opcode, (uint32_t[]){__VA_ARGS__}, sizeof((uint32_t[]){__VA_ARGS__}) / 4, -1)

static int add_text(uint32_t *arguments, const char *text) { //returns how many arguments it takes
  arguments[0] = strlen(text) + 1;
  memset(arguments + 1, 0, (arguments[0] + 3) / 4 * 4);
  strcpy((char *)(arguments + 1), text);
  return 1 + (arguments[0] + 3) / 4;
}

static void send_text(uint32_t object, uint32_t opcode, const char *text) {
  uint32_t arguments[32];
  send_host(object, opcode, arguments, add_text(arguments, text), -1);
}

//mouse and keyboard, in the form of libinput events
enum {DEVICE_ADDED = 1, KEY = 300, MOTION = 401, BUTTON, WHEEL = 404, FINGER, CONTINUOUS};
struct event {
  struct event *next;
  int type;
  uint32_t code, pressed;
  uint64_t time;
  double x, y;
  int has[2];
};
static struct event *events, **last_event = &events, scroll;
static uint8_t keys[768 / 8];
static int scroll_source = -1;

//programs without libinput read the device file of the keyboard and mouse
#define INPUT_DEVICE "/dev/input/event0"
static int readers[8], reader_count;

static void tell_readers(uint32_t type, uint32_t code, int32_t value) {
  struct input_event list[2] = {{.type = type, .code = code, .value = value}, {.type = EV_SYN, .code = SYN_REPORT}};
  for (int i = 0; i < reader_count; i++)
    if (send(readers[i], list, sizeof(list), MSG_NOSIGNAL | MSG_DONTWAIT) < 0 && errno != EAGAIN) {
      syscall(SYS_close, readers[i]);
      readers[i--] = readers[--reader_count];
    }
}

static struct event *add_event(int type) {
  struct event *event = calloc(1, sizeof(*event));
  event->type = type;
  event->time = now_usec();
  *last_event = event;
  last_event = &event->next;
  set_ready(input_ready, 1);
  return event;
}

static void add_key(uint32_t code, int pressed) {
  if (code >= 768 || !!(keys[code / 8] & 1 << code % 8) == pressed)
    return;
  keys[code / 8] ^= 1 << code % 8;
  tell_readers(EV_KEY, code, pressed);
  struct event *event = add_event(KEY);
  event->code = code;
  event->pressed = pressed;
}

static void add_motion(uint32_t x, uint32_t y) {
  static int last_x, last_y;
  int new_x = (int32_t)x / 256, new_y = (int32_t)y / 256;
  if (new_x != last_x)
    tell_readers(EV_REL, REL_X, new_x - last_x);
  if (new_y != last_y)
    tell_readers(EV_REL, REL_Y, new_y - last_y);
  last_x = new_x, last_y = new_y;
  struct event *event = add_event(MOTION);
  event->x = (int32_t)x / 256.0 / width;
  event->y = (int32_t)y / 256.0 / height;
}

static void finish_scroll(void) {
  if (!scroll.has[0] && !scroll.has[1])
    return;
  if (scroll.y)
    tell_readers(EV_REL, REL_WHEEL, scroll.y < 0 ? 1 : -1);
  struct event *event = add_event(scroll_source == 1 ? FINGER : scroll_source == 2 ? CONTINUOUS : WHEEL);
  event->x = scroll.x;
  event->y = scroll.y;
  memcpy(event->has, scroll.has, sizeof(scroll.has));
  memset(&scroll, 0, sizeof(scroll));
  scroll_source = -1;
}

//the monitor
enum {CONNECTOR = 31, ENCODER, CRTC, PLANE};
enum {CONNECTOR_CRTC, CRTC_ACTIVE, CRTC_MODE, PLANE_TYPE, PLANE_FORMATS, PLANE_FB, PLANE_CRTC, SRC_X, SRC_Y, SRC_W, SRC_H, CRTC_X, CRTC_Y, CRTC_W, CRTC_H, PROPERTIES};
#define PROPERTY 100 //number of the first one
static const struct {uint32_t object; const char *name; uint32_t flags;} properties[PROPERTIES] = {
  {CONNECTOR, "CRTC_ID", DRM_MODE_PROP_OBJECT}, {CRTC, "ACTIVE", DRM_MODE_PROP_RANGE}, {CRTC, "MODE_ID", DRM_MODE_PROP_BLOB},
  {PLANE, "type", DRM_MODE_PROP_ENUM | DRM_MODE_PROP_IMMUTABLE}, {PLANE, "IN_FORMATS", DRM_MODE_PROP_BLOB | DRM_MODE_PROP_IMMUTABLE}, {PLANE, "FB_ID", DRM_MODE_PROP_OBJECT}, {PLANE, "CRTC_ID", DRM_MODE_PROP_OBJECT},
  {PLANE, "SRC_X", DRM_MODE_PROP_RANGE}, {PLANE, "SRC_Y", DRM_MODE_PROP_RANGE}, {PLANE, "SRC_W", DRM_MODE_PROP_RANGE}, {PLANE, "SRC_H", DRM_MODE_PROP_RANGE},
  {PLANE, "CRTC_X", DRM_MODE_PROP_SIGNED_RANGE}, {PLANE, "CRTC_Y", DRM_MODE_PROP_SIGNED_RANGE}, {PLANE, "CRTC_W", DRM_MODE_PROP_RANGE}, {PLANE, "CRTC_H", DRM_MODE_PROP_RANGE}};
static uint64_t values[PROPERTIES] = {[PLANE_TYPE] = 1}; //1: the main picture. Without the others, the desktop draws the mouse pointer into it
static const uint32_t formats[] = {DRM_FORMAT_XRGB8888, DRM_FORMAT_ARGB8888};
static struct {uint64_t modifier; uint32_t formats;} modifiers[64]; //how the host wants its pictures to be stored
static uint32_t modifier_count;
static struct blob {struct blob *next; uint32_t id, length; void *data;} *blobs;
static struct picture {struct picture *next; uint32_t id, width, height;} *pictures; //id: also the number of the wl_buffer on the host
static uint32_t next_blob = 1000, sequence;
static void *flip_data; //for the desktop, to recognize its picture
static int flip_waits, screen_closed;

static void add_modifier(uint32_t format, uint64_t modifier) {
  uint32_t i, bit = 0;
  while (bit < LENGTH(formats) && formats[bit] != format)
    bit++;
  for (i = 0; i < modifier_count && modifiers[i].modifier != modifier; i++);
  if (bit == LENGTH(formats) || i == LENGTH(modifiers))
    return;
  if (i == modifier_count)
    modifiers[modifier_count++].modifier = modifier;
  modifiers[i].formats |= 1 << bit;
}

static uint32_t add_blob(const void *data, uint32_t length) {
  struct blob *blob = malloc(sizeof(*blob));
  *blob = (struct blob){blobs, next_blob++, length, malloc(length)};
  memcpy(blob->data, data, length);
  blobs = blob;
  return blob->id;
}

static struct drm_mode_modeinfo get_mode(void) { //60 pictures per second
  struct drm_mode_modeinfo mode = {.clock = (width + 160) * (height + 30) * 60 / 1000, .hdisplay = width, .hsync_start = width + 48, .hsync_end = width + 80, .htotal = width + 160,
    .vdisplay = height, .vsync_start = height + 3, .vsync_end = height + 8, .vtotal = height + 30, .vrefresh = 60, .type = DRM_MODE_TYPE_PREFERRED | DRM_MODE_TYPE_DRIVER};
  snprintf(mode.name, sizeof(mode.name), "%dx%d", width, height);
  return mode;
}

static uint32_t get_device(uint32_t device, int kind, int exists) { //kind 0: mouse, 1: keyboard
  if (exists && !device)
    SEND(SEAT, kind, device = new_id());
  else if (!exists && device)
    send_host(device, kind ? 0 : 1, NULL, 0, -1), device = 0;
  return device;
}

//messages from the host
static void handle(uint32_t object, uint32_t opcode, uint32_t *a, uint32_t length) {
  if (object == DISPLAY && opcode == 0) {
    fprintf(stderr, "fake-screen: error from the host: %s\n", (char *)(a + 3));
  } else if (object == DISPLAY && opcode == 1 && a[0] >= FIRST_FREE) {
    if (free_count % 64 == 0)
      free_ids = realloc(free_ids, (free_count + 64) * sizeof(*free_ids));
    free_ids[free_count++] = a[0];
  } else if (object == REGISTRY && opcode == 0) {
    static const struct {const char *name; uint32_t id, version;} wanted[] = {{"wl_compositor", COMPOSITOR, 4}, {"zwp_linux_dmabuf_v1", DMABUF, 3}, {"wl_seat", SEAT, 5}, {"xdg_wm_base", SHELL, 1}, {"wl_shm", SHM, 1}, {"wp_viewporter", VIEWPORTER, 1}, {"zxdg_decoration_manager_v1", DECORATIONS, 1}};
    uint32_t version = a[length - 1];
    for (unsigned i = 0; i < LENGTH(wanted); i++) {
      if (strcmp((char *)(a + 2), wanted[i].name))
        continue;
      uint32_t arguments[32] = {a[0]};
      int count = 1 + add_text(arguments + 1, wanted[i].name);
      arguments[count++] = version < wanted[i].version ? version : wanted[i].version;
      arguments[count++] = wanted[i].id;
      send_host(REGISTRY, 0, arguments, count, -1);
      can_scale |= wanted[i].id == VIEWPORTER;
      can_decorate |= wanted[i].id == DECORATIONS;
    }
  } else if (object == sync_id) {
    sync_id = 0;
  } else if (object == frame_id) {
    frame_id = 0;
  } else if (object == DMABUF && opcode == 1) {
    add_modifier(a[0], (uint64_t)a[1] << 32 | a[2]);
  } else if (object == SHELL) {
    SEND(SHELL, 3, a[0]);
  } else if (object == WINDOW && opcode == 0) {
    if (a[0] && a[1] && (a[0] != (uint32_t)width || a[1] != (uint32_t)height)) {
      width = a[0];
      height = a[1];
      if (configured)
        set_ready(hotplug_ready, 1);
    }
  } else if (object == SHELL_SURFACE) {
    SEND(SHELL_SURFACE, 4, a[0]);
    configured = 1;
    if (can_scale && no_seat() && values[PLANE_FB]) { //the program may draw nothing new for a long time
      SEND(VIEWPORT, 2, width, height);
      SEND(SHELL_SURFACE, 3, 0, 0, width, height);
      send_host(SURFACE, 6, NULL, 0, -1);
    }
  } else if (object == SEAT && opcode == 0) { //a mouse or keyboard was connected or removed
    pointer = get_device(pointer, 0, a[0] & 1);
    keyboard = get_device(keyboard, 1, a[0] & 2);
    for (int code = 0; code < 768 && !keyboard; code++)
      add_key(code, 0);
  } else if (object && object == pointer) {
    if (opcode == 0) {
      SEND(pointer, 0, a[0], 0, 0, 0); //the desktop draws its own pointer
      add_motion(a[2], a[3]);
    } else if (opcode == 2) {
      add_motion(a[1], a[2]);
    } else if (opcode == 3) {
      tell_readers(EV_KEY, a[2], a[3]);
      struct event *event = add_event(BUTTON);
      event->code = a[2];
      event->pressed = a[3];
    } else if (opcode == 4) { //1: horizontal
      scroll.has[a[1]] = 1;
      *(a[1] ? &scroll.x : &scroll.y) += (int32_t)a[2] / 256.0;
    } else if (opcode == 6) {
      scroll_source = a[0];
    } else if (opcode == 7) {
      scroll.has[a[1]] = 1;
    } else if (opcode == 5) {
      finish_scroll();
    }
  } else if (object && object == keyboard) {
    if (opcode == 1) {
      for (uint32_t i = 0; i < a[2] / 4; i++)
        add_key(a[3 + i], 1);
    } else if (opcode == 2) {
      for (int code = 0; code < 768; code++)
        add_key(code, 0);
    } else if (opcode == 3) {
      add_key(a[2], a[3]);
    }
  }
}

static int receive(int wait) { //handle everything that the host sent. Returns -1 if it is gone
  static uint32_t buffer[16384];
  static size_t filled;
  while (1) {
    char control[CMSG_SPACE(28 * sizeof(int))];
    struct iovec part = {(char *)buffer + filled, sizeof(buffer) - filled};
    struct msghdr header = {.msg_iov = &part, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof(control)};
    if (wait)
      poll(&(struct pollfd){.fd = host, .events = POLLIN}, 1, 5000);
    ssize_t count = recvmsg(host, &header, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
    if (count < 0 && errno == EINTR)
      continue;
    if (count < 0 && errno == EAGAIN)
      return wait ? -1 : 0;
    if (count <= 0) {
      epoll_ctl(screen, EPOLL_CTL_DEL, host, NULL);
      return -1;
    }
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&header); c; c = CMSG_NXTHDR(&header, c)) //the keyboard layout. The desktop has its own
      for (size_t i = 0; c->cmsg_type == SCM_RIGHTS && i < (c->cmsg_len - CMSG_LEN(0)) / sizeof(int); i++)
        close(((int *)CMSG_DATA(c))[i]);
    filled += count;
    size_t start = 0;
    while (filled - start >= 8) {
      uint32_t *message = (uint32_t *)((char *)buffer + start), size = message[1] >> 16;
      if (size < 8 || filled - start < size)
        break;
      handle(message[0], message[1] & 0xffff, message + 2, size / 4 - 2);
      start += size;
    }
    memmove(buffer, (char *)buffer + start, filled - start);
    filled -= start;
    if (wait)
      return 0;
  }
}

static int synchronize(void) { //wait until the host has done everything
  sync_id = new_id();
  SEND(DISPLAY, 0, sync_id);
  while (sync_id)
    if (receive(1) < 0)
      return -1;
  return 0;
}

static void watch(int fd) {
  epoll_ctl(screen, EPOLL_CTL_ADD, fd, &(struct epoll_event){.events = EPOLLIN, .data.fd = fd});
}

static int driver_works(void) { //is the graphics driver of the guest new enough for this GPU? Try it in another process, because it may crash
  int status = 1;
  pid_t child = fork();
  if (!child) {
    void *gbm = dlopen("libgbm.so.1", RTLD_NOW | RTLD_GLOBAL), *egl = dlopen("libEGL.so.1", RTLD_NOW | RTLD_GLOBAL);
    void *(*create)(int) = gbm ? dlsym(gbm, "gbm_create_device") : NULL;
    void *(*get)(void *) = egl ? dlsym(egl, "eglGetDisplay") : NULL, *(*find)(const char *) = egl ? dlsym(egl, "eglGetProcAddress") : NULL;
    unsigned (*initialize)(void *, int *, int *) = egl ? dlsym(egl, "eglInitialize") : NULL;
    if (!create || !get || !find || !initialize)
      _exit(0); //it does not use this driver
    setenv("EGL_PLATFORM", "gbm", 1);
    void *device = create(gpu), *display = device ? get(device) : NULL;
    if (!display || !initialize(display, NULL, NULL))
      _exit(1);
    const char *(*get_name)(void *) = (const char *(*)(void *))find("eglGetDisplayDriverName");
    const char *name = get_name ? get_name(display) : NULL;
    _exit(name && strstr(name, "swrast"));
  }
  while (waitpid(child, &status, 0) < 0 && errno == EINTR);
  return !status;
}

static int open_window(void) {
  SEND(COMPOSITOR, 0, SURFACE);
  SEND(SHELL, 2, SHELL_SURFACE, SURFACE);
  if (can_scale)
    SEND(VIEWPORTER, 1, VIEWPORT, SURFACE);
  SEND(SHELL_SURFACE, 1, WINDOW);
  if (can_decorate) { //without this, labwc thinks that the window draws its own title bar
    SEND(DECORATIONS, 1, DECORATION, WINDOW);
    SEND(DECORATION, 1, 2);
  }
  //window-relay shows this in the title of the window
  send_text(WINDOW, 3, software ? "vdesktop:Wayland, fake screen, fake GPU" : "vdesktop:Wayland, fake screen");
  send_host(SURFACE, 6, NULL, 0, -1);
  while (!configured)
    if (receive(1) < 0)
      return -1;
  return 0;
}

static int reopen_window(void) { //another program may have used the window since this one closed the monitor. The last one that asks for it gets it
  if (can_decorate)
    SEND(DECORATION, 0);
  SEND(WINDOW, 0);
  if (can_scale)
    SEND(VIEWPORT, 0);
  SEND(SHELL_SURFACE, 0);
  SEND(SURFACE, 0);
  frame_id = flip_waits = configured = screen_closed = 0;
  values[PLANE_FB] = 0;
  return synchronize() < 0 ? -1 : open_window(); //the numbers can only be used again when the host has forgotten them
}

static int start(void) { //open the window. Returns 0 if it worked
  if (screen >= 0)
    return 0;
  for (int i = 128; gpu < 0 && i < 192; i++) {
    snprintf(gpu_path, sizeof(gpu_path), "/dev/dri/renderD%d", i);
    gpu = open(gpu_path, O_RDWR | O_CLOEXEC);
  }
  if (gpu >= 0 && no_seat() && !driver_works()) {
    fprintf(stderr, "fake-screen: the graphics driver of this system does not know this graphics processor. Drawing with the CPU\n");
    close(gpu);
    gpu = -1;
  }
  if (gpu < 0) {
    software = 1;
    strcpy(gpu_path, "/dev/null");
    gpu = open(gpu_path, O_RDWR | O_CLOEXEC);
    memory = memfd_create("vdesktop-pictures", MFD_CLOEXEC);
    if (ftruncate(memory, MEMORY)) {} //only takes what is really used
  }
  struct sockaddr_un address = {AF_UNIX, HOST};
  host = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (access(HOST, F_OK))
    strcpy(address.sun_path, X11_HOST);
  if (connect(host, (struct sockaddr *)&address, sizeof(address)) < 0) {
    fprintf(stderr, "fake-screen: cannot connect to the host\n");
    return -1;
  }
  screen = epoll_create1(EPOLL_CLOEXEC);
  timer = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
  input_ready = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  hotplug_ready = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  watch(host);
  watch(timer);
  add_event(DEVICE_ADDED);
  
  SEND(DISPLAY, 1, REGISTRY);
  if (synchronize() < 0)
    return -1;
  if (software)
    send_host(SHM, 0, (uint32_t[]){POOL, MEMORY}, 2, memory);
  if (open_window() < 0)
    return -1;
  
  struct {struct drm_format_modifier_blob header; uint32_t formats[LENGTH(formats)]; struct drm_format_modifier modifiers[LENGTH(modifiers)];} list =
    {.header = {.version = FORMAT_BLOB_CURRENT, .count_formats = LENGTH(formats)}};
  list.header.formats_offset = (char *)list.formats - (char *)&list;
  list.header.count_modifiers = modifier_count;
  list.header.modifiers_offset = (char *)list.modifiers - (char *)&list;
  memcpy(list.formats, formats, sizeof(formats));
  for (uint32_t i = 0; i < modifier_count; i++)
    list.modifiers[i] = (struct drm_format_modifier){.formats = modifiers[i].formats, .modifier = modifiers[i].modifier};
  values[PLANE_FORMATS] = add_blob(&list, sizeof(list));
  return 0;
}

static void take_seat(void) {
  active = 1;
  if (!no_seat())
    unsetenv("LD_PRELOAD"); //not for the programs that the desktop starts
}

__attribute__((constructor)) static void rename_terminal(void) { //for the shell after the login. (see console-login)
  const char *wanted = getenv("VDESKTOP_TERMINAL");
  if (!wanted)
    return;
  char name[64] = "";
  int fd = isatty(0) && !ttyname_r(0, name, sizeof(name)) && strcmp(name, wanted) ? open(wanted, O_RDWR) : -1;
  struct stat old, new;
  if (fd > 2 && !fstat(0, &old) && !fstat(fd, &new) && old.st_rdev == new.st_rdev)
    for (int i = 0; i < 3; i++)
      dup2(fd, i);
  if (fd > 2)
    close(fd);
  unsetenv("VDESKTOP_TERMINAL");
}

static void *pump(void *data) { //without a session, nobody waits for news from the host
  while (poll(&(struct pollfd){.fd = host, .events = POLLIN}, 1, -1) >= 0 || errno == EINTR) {
    LOCK
    if (receive(0) < 0)
      break;
  }
  return data;
}

static int open_device(const char *path, int flags) { //returns -1 if this is not the monitor or the keyboard
  static pthread_t thread;
  if (!no_seat() || !path || (strcmp(path, CARD) && strcmp(path, INPUT_DEVICE)))
    return -1;
  LOCK
  if (!strcmp(path, INPUT_DEVICE)) {
    int pair[2];
    if (reader_count == LENGTH(readers) || socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair))
      return -1;
    readers[reader_count++] = pair[0];
    if (flags & O_NONBLOCK)
      fcntl(pair[1], F_SETFL, O_NONBLOCK);
    return pair[1];
  }
  if (start() < 0 || (screen_closed && reopen_window() < 0))
    return -1;
  take_seat();
  if (!thread)
    pthread_create(&thread, NULL, pump, NULL);
  return screen;
}
#define OPEN(name) int name(const char *path, int flags, ...) { \
  va_list list; \
  va_start(list, flags); \
  int fd = open_device(path, flags), mode = flags & (O_CREAT | O_TMPFILE) ? va_arg(list, int) : 0; \
  va_end(list); \
  return fd >= 0 ? fd : syscall(SYS_openat, AT_FDCWD, path, flags | O_LARGEFILE, mode); \
}
OPEN(open)
OPEN(open64)

static int is_input(int fd) {
  struct sockaddr_un address;
  struct ucred peer;
  socklen_t length = sizeof(address), size = sizeof(peer);
  return reader_count && !getsockname(fd, (struct sockaddr *)&address, &length) && address.sun_family == AF_UNIX && length == sizeof(address.sun_family) && fd != host
    && !getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) && peer.pid == getpid();
}
int ioctl(int fd, unsigned long request, ...) {
  va_list list;
  va_start(list, request);
  void *data = va_arg(list, void *);
  va_end(list);
  if (_IOC_TYPE(request) == UINPUT_IOCTL_BASE && no_seat()) //for a virtual keyboard. The real one would type on the host, so start-plain makes one that does nothing
    return _IOC_DIR(request) & _IOC_READ ? errno = EINVAL, -1 : 0;
  if (_IOC_TYPE(request) != 'E' || !is_input(fd))
    return syscall(SYS_ioctl, fd, request, data);
  unsigned size = _IOC_SIZE(request), number = _IOC_NR(request);
  if (request == EVIOCGRAB)
    return 0;
  if (request == EVIOCGVERSION)
    return *(int *)data = EV_VERSION, 0;
  if (_IOC_DIR(request) != _IOC_READ || (number >= 0x40 && number < 0x80)) //it has no axes
    return errno = EINVAL, -1;
  memset(data, 0, size);
  if (number == _IOC_NR(EVIOCGNAME(0)))
    return snprintf(data, size, "vdesktop") + 1;
  #define BIT(bit) if ((bit) / 8 < size) ((uint8_t *)data)[(bit) / 8] |= 1 << (bit) % 8;
  if (number == 0x20) { //which kinds of events?
    BIT(EV_SYN) BIT(EV_KEY) BIT(EV_REL)
  } else if (number == 0x20 + EV_REL) {
    BIT(REL_X) BIT(REL_Y) BIT(REL_WHEEL)
  } else if (number == 0x20 + EV_KEY) {
    for (unsigned code = 1; code < 249; code++)
      BIT(code)
    for (unsigned code = BTN_LEFT; code <= BTN_TASK; code++)
      BIT(code)
  }
  return size;
}

//SDL loads these libraries by itself, and asks them for their functions. Let it find the ones of this file first
void *dlopen(const char *name, int flags) {
  void *(*real)(const char *, int) = dlsym(RTLD_NEXT, "dlopen");
  const char *file = name && strrchr(name, '/') ? strrchr(name, '/') + 1 : name;
  if (!file || !no_seat() || (strncmp(file, "libdrm.so", 9) && strncmp(file, "libgbm.so", 9) && strncmp(file, "libudev.so", 10) && strncmp(file, "libinput.so", 11)))
    return real(name, flags);
  return real(name, flags | RTLD_GLOBAL) ? real(NULL, RTLD_LAZY) : NULL;
}

//libseat: may a program use the screen and keyboard?
struct libseat {const struct {void (*enable)(struct libseat *, void *), (*disable)(struct libseat *, void *);} *listener; void *data; int enabled;};
static struct libseat seat;

struct libseat *libseat_open_seat(const void *listener, void *data) {
  if (start() < 0) {
    errno = ENODEV;
    return NULL;
  }
  take_seat();
  seat = (struct libseat){listener, data, 0};
  seat_ready = eventfd(1, EFD_CLOEXEC | EFD_NONBLOCK);
  return &seat;
}
int libseat_dispatch(struct libseat *s, int timeout) {
  (void)timeout;
  set_ready(seat_ready, 0);
  if (s->enabled)
    return 0;
  s->enabled = 1;
  s->listener->enable(s, s->data);
  return 1;
}
int libseat_open_device(struct libseat *s, const char *path, int *fd) {
  (void)s;
  *fd = strcmp(path, CARD) ? open(path, O_RDWR | O_CLOEXEC | O_NONBLOCK) : screen;
  return *fd < 0 ? -1 : *fd;
}
int libseat_get_fd(struct libseat *s) { (void)s; return seat_ready; }
const char *libseat_seat_name(struct libseat *s) { (void)s; return "seat0"; }
int libseat_close_device(struct libseat *s, int id) { (void)s; (void)id; return 0; }
int libseat_close_seat(struct libseat *s) { (void)s; return 0; }
int libseat_disable_seat(struct libseat *s) { (void)s; return 0; }
int libseat_switch_session(struct libseat *s, int number) { (void)s; (void)number; errno = ENOSYS; return -1; }
void libseat_set_log_handler(void *handler) { (void)handler; }
void libseat_set_log_level(int level) { (void)level; }

int close(int fd) { //the desktop may close its screen and open it again
  if (fd < 0 || fd != screen)
    return REAL(close)(fd);
  screen_closed = 1;
  return 0;
}

//libudev: tells the desktop that the monitor has changed, when the window gets another size
struct udev_monitor;
static struct udev_monitor *monitor, *gamepad_monitor;
static int gamepad_news = -1; //nobody plugs in a gamepad here. Say once that there is nothing: the game launcher of batocera waits for the first news before it ends
static int fake_device; //its address stands for our mouse, keyboard and screen

int udev_monitor_filter_add_match_subsystem_devtype(struct udev_monitor *m, const char *subsystem, const char *type) {
  if (seat.listener && !strcmp(subsystem, "drm")) //libgudev uses this too, but gnome hears about it from hotplug()
    monitor = m;
  if (no_seat() && !strcmp(subsystem, "input")) {
    gamepad_monitor = m;
    gamepad_news = eventfd(1, EFD_CLOEXEC | EFD_NONBLOCK);
  }
  return REAL(udev_monitor_filter_add_match_subsystem_devtype)(m, subsystem, type);
}
int udev_monitor_get_fd(struct udev_monitor *m) {
  return m && m == monitor ? hotplug_ready : m && m == gamepad_monitor ? gamepad_news : REAL(udev_monitor_get_fd)(m);
}
void *udev_monitor_receive_device(struct udev_monitor *m) {
  uint64_t value;
  if (m && m == gamepad_monitor)
    return read(gamepad_news, &value, 8) == 8 ? errno = 0, NULL : NULL;
  if (!m || m != monitor)
    return REAL(udev_monitor_receive_device)(m);
  return read(hotplug_ready, &value, 8) == 8 ? &fake_device : NULL;
}
const char *udev_device_get_devnode(void *device) {
  return device == &fake_device ? INPUT_DEVICE : REAL(udev_device_get_devnode)(device);
}
const char *udev_device_get_property_value(void *device, const char *key) {
  if (device != &fake_device)
    return REAL(udev_device_get_property_value)(device, key);
  return !strcmp(key, "ID_INPUT") || !strcmp(key, "ID_INPUT_MOUSE") || !strcmp(key, "ID_INPUT_KEYBOARD") ? "1" : NULL;
}
void *udev_device_get_parent(void *device) { return device == &fake_device ? NULL : REAL(udev_device_get_parent)(device); }
void *udev_device_unref(void *device) {
  return device == &fake_device ? NULL : REAL(udev_device_unref)(device);
}

//a search for input devices finds only this one. In a container it would list those of the host, which cannot be opened
#define FAKE_PATH "/sys/devices/virtual/vdesktop"
static void *input_search, *gamepad_search;
static int fake_entry;
int udev_enumerate_add_match_subsystem(void *search, const char *subsystem) {
  if (no_seat() && !strcmp(subsystem, "input"))
    input_search = search;
  return REAL(udev_enumerate_add_match_subsystem)(search, subsystem);
}
int udev_enumerate_add_match_property(void *search, const char *name, const char *value) {
  if (no_seat() && !strcmp(name, "ID_INPUT_JOYSTICK"))
    gamepad_search = search;
  return REAL(udev_enumerate_add_match_property)(search, name, value);
}
void *udev_enumerate_unref(void *search) {
  if (search == input_search)
    input_search = NULL;
  if (search == gamepad_search)
    gamepad_search = NULL;
  return REAL(udev_enumerate_unref)(search);
}
void *udev_enumerate_get_list_entry(void *search) { return search && search == gamepad_search ? NULL : search && search == input_search ? &fake_entry : REAL(udev_enumerate_get_list_entry)(search); }
void *udev_list_entry_get_next(void *entry) { return entry == &fake_entry ? NULL : REAL(udev_list_entry_get_next)(entry); }
const char *udev_list_entry_get_name(void *entry) { return entry == &fake_entry ? FAKE_PATH : REAL(udev_list_entry_get_name)(entry); }
void *udev_device_new_from_syspath(void *udev, const char *path) { return !strcmp(path, FAKE_PATH) ? &fake_device : REAL(udev_device_new_from_syspath)(udev, path); }
void *udev_device_get_parent_with_subsystem_devtype(void *device, const char *subsystem, const char *type) {
  return device == &fake_device ? NULL : REAL(udev_device_get_parent_with_subsystem_devtype)(device, subsystem, type);
}
#define FAKE(name, value) const char *name(void *device) { return device == &fake_device ? value : REAL(name)(device); }
FAKE(udev_device_get_syspath, FAKE_PATH)
FAKE(udev_device_get_subsystem, "input")
FAKE(udev_device_get_action, "add")
FAKE(udev_device_get_devtype, NULL)
FAKE(udev_device_get_sysname, "event0")
const char *udev_device_get_sysattr_value(void *device, const char *name) { return device == &fake_device ? NULL : REAL(udev_device_get_sysattr_value)(device, name); }
dev_t udev_device_get_devnum(void *device) { return device == &fake_device ? makedev(13, 64) : REAL(udev_device_get_devnum)(device); }

//gnome asks logind for the devices, and finds them with libgudev. Everything in here is only used by programs that have these libraries, so take their other functions from the program
#define GLIB(type, name, ...) ((type (*)(__VA_ARGS__))dlsym(RTLD_DEFAULT, #name))
static void *udev_client, *card, *card_search, *device_list;

static int is_session(void *proxy) {
  const char *interface = GLIB(const char *, g_dbus_proxy_get_interface_name, void *)(proxy);
  return interface && !strcmp(interface, "org.freedesktop.login1.Session");
}
static void drop_parameters(void *parameters) {
  if (parameters)
    GLIB(void, g_variant_unref, void *)(GLIB(void *, g_variant_ref_sink, void *)(parameters));
}
void *g_dbus_proxy_call_sync(void *proxy, const char *method, void *parameters, int flags, int timeout, void *cancellable, void **error) {
  int take = !strcmp(method, "TakeControl");
  if ((!take && (!active || (strcmp(method, "ReleaseControl") && strcmp(method, "ReleaseDevice")))) || !is_session(proxy) || (take && start() < 0))
    return REAL(g_dbus_proxy_call_sync)(proxy, method, parameters, flags, timeout, cancellable, error);
  if (take)
    take_seat();
  drop_parameters(parameters);
  return GLIB(void *, g_variant_new, const char *, ...)("()");
}
void *g_dbus_proxy_call_with_unix_fd_list_sync(void *proxy, const char *method, void *parameters, int flags, int timeout, void *list, void **new_list, void *cancellable, void **error) {
  if (!active || strcmp(method, "TakeDevice") || !is_session(proxy))
    return REAL(g_dbus_proxy_call_with_unix_fd_list_sync)(proxy, method, parameters, flags, timeout, list, new_list, cancellable, error);
  drop_parameters(parameters);
  if (!device_list)
    device_list = GLIB(void *, g_unix_fd_list_new, void)();
  *new_list = GLIB(void *, g_object_ref, void *)(device_list);
  return GLIB(void *, g_variant_new, const char *, ...)("(hb)", 0, 0);
}
void *g_dbus_proxy_get_cached_property(void *proxy, const char *name) { //without virtual terminals, logind makes a new session the active one as soon as it exists. The login screen would stop before it can start the desktop
  if (!active || strcmp(name, "Active") || !is_session(proxy))
    return REAL(g_dbus_proxy_get_cached_property)(proxy, name);
  return GLIB(void *, g_variant_ref_sink, void *)(GLIB(void *, g_variant_new, const char *, ...)("b", 1));
}
int g_unix_fd_list_get(void *list, int index, void **error) { //the real one makes a copy of the file number, which would not be recognized
  return list && list == device_list ? screen : REAL(g_unix_fd_list_get)(list, index, error);
}

static int hotplug(int fd, int condition, void *data) {
  (void)condition; (void)data;
  set_ready(fd, 0);
  GLIB(void, g_signal_emit_by_name, void *, const char *, ...)(udev_client, "uevent", "change", card);
  return 1;
}
void *g_udev_client_new(const char *const *subsystems) {
  void *client = REAL(g_udev_client_new)(subsystems);
  for (; subsystems && *subsystems; subsystems++)
    if (!strcmp(*subsystems, "drm"))
      udev_client = client;
  return client;
}
void *g_udev_enumerator_add_match_name(void *search, const char *name) {
  if (active && !strcmp(name, "card*"))
    card_search = search;
  return REAL(g_udev_enumerator_add_match_name)(search, name);
}
void *g_udev_enumerator_execute(void *search) {
  if (!search || search != card_search || !udev_client)
    return REAL(g_udev_enumerator_execute)(search);
  card_search = NULL;
  if (!card) { //the part of the GPU that draws pretends to be the part with the monitor
    card = GLIB(void *, g_udev_client_query_by_device_file, void *, const char *)(udev_client, gpu_path); //without a GPU, any other device
    if (!card)
      return NULL;
    GLIB(unsigned, g_unix_fd_add, int, int, void *, void *)(hotplug_ready, POLLIN, hotplug, NULL);
  }
  return GLIB(void *, g_list_append, void *, void *)(NULL, GLIB(void *, g_object_ref, void *)(card));
}
const char *g_udev_device_get_device_file(void *device) { return device && device == card ? gpu_path : REAL(g_udev_device_get_device_file)(device); }
const char *g_udev_device_get_subsystem(void *device) { return device && device == card ? "drm" : REAL(g_udev_device_get_subsystem)(device); } //without a GPU it is another device, and gnome ignores news from those
const char *g_udev_device_get_property(void *device, const char *key) {
  return software && device && device == card && !strcmp(key, "DEVTYPE") ? "drm_minor" : REAL(g_udev_device_get_property)(device, key);
}
int g_udev_device_get_property_as_boolean(void *device, const char *key) {
  return (device && device == card && !strcmp(key, "HOTPLUG")) || REAL(g_udev_device_get_property_as_boolean)(device, key);
}

//libinput. Other programs use it too, so only for the one with the seat
static int fake_input;
#define INPUT(type, name, parameters, arguments, ...) type name parameters { if (!active) return REAL(name) arguments; __VA_ARGS__ }
#define EVENT(type, name, value) type name(struct event *event) { if (!active) return REAL(name)(event); return value; }
INPUT(void *, libinput_udev_create_context, (const void *interface, void *data, void *udev), (interface, data, udev), return &fake_input;)
INPUT(int, libinput_get_fd, (void *input), (input), return input_ready;)
INPUT(int, libinput_dispatch, (void *input), (input), LOCK set_ready(input_ready, 0); return 0;)
INPUT(int, libinput_next_event_type, (void *input), (input), LOCK return events ? events->type : 0;)
INPUT(void *, libinput_get_event, (void *input), (input), LOCK
  struct event *event = events;
  if (event && !(events = event->next))
    last_event = &events;
  return event;)
void libinput_event_destroy(struct event *event) { active ? free(event) : REAL(libinput_event_destroy)(event); }
EVENT(int, libinput_event_get_type, event->type)
EVENT(void *, libinput_event_get_device, &fake_device)
EVENT(void *, libinput_event_get_keyboard_event, event)
EVENT(void *, libinput_event_get_pointer_event, event)
EVENT(uint32_t, libinput_event_keyboard_get_key, event->code)
EVENT(int, libinput_event_keyboard_get_key_state, event->pressed)
EVENT(uint64_t, libinput_event_keyboard_get_time_usec, event->time)
EVENT(uint32_t, libinput_event_keyboard_get_time, event->time / 1000)
EVENT(uint64_t, libinput_event_pointer_get_time_usec, event->time)
EVENT(uint32_t, libinput_event_pointer_get_time, event->time / 1000)
EVENT(uint32_t, libinput_event_pointer_get_button, event->code)
EVENT(int, libinput_event_pointer_get_button_state, event->pressed)
EVENT(uint32_t, libinput_event_pointer_get_seat_button_count, event->pressed) //how often this button is pressed, on all mice
EVENT(uint32_t, libinput_event_keyboard_get_seat_key_count, event->pressed)
EVENT(double, libinput_event_pointer_get_dx, event->x * 0) //the mouse only reports where it is
EVENT(double, libinput_event_pointer_get_dy, event->x * 0)
EVENT(double, libinput_event_pointer_get_dx_unaccelerated, event->x * 0)
EVENT(double, libinput_event_pointer_get_dy_unaccelerated, event->x * 0)
INPUT(double, libinput_event_pointer_get_absolute_x_transformed, (struct event *event, uint32_t size), (event, size), return event->x * size;)
INPUT(double, libinput_event_pointer_get_absolute_y_transformed, (struct event *event, uint32_t size), (event, size), return event->y * size;)
//axis 0 is vertical, like in wayland
INPUT(int, libinput_event_pointer_has_axis, (struct event *event, int axis), (event, axis), return event->has[axis];)
INPUT(double, libinput_event_pointer_get_scroll_value, (struct event *event, int axis), (event, axis), return axis ? event->x : event->y;)
INPUT(double, libinput_event_pointer_get_scroll_value_v120, (struct event *event, int axis), (event, axis), return (axis ? event->x : event->y) * 8;) //a wheel moves 15 per click on the host
INPUT(double, libinput_event_pointer_get_axis_value, (struct event *event, int axis), (event, axis), return axis ? event->x : event->y;)
INPUT(double, libinput_event_pointer_get_axis_value_discrete, (struct event *event, int axis), (event, axis), return (axis ? event->x : event->y) / 15;)
EVENT(void *, libinput_event_keyboard_get_base_event, event)
EVENT(void *, libinput_event_pointer_get_base_event, event)
INPUT(void *, libinput_device_get_udev_device, (void *device), (device), return device;)
INPUT(const char *, libinput_device_get_name, (void *device), (device), return "vdesktop";)
INPUT(const char *, libinput_device_get_sysname, (void *device), (device), return "event0";)
INPUT(int, libinput_device_has_capability, (void *device, int capability), (device, capability), return capability < 2;) //keyboard, mouse
static void *device_data;
INPUT(void *, libinput_device_get_user_data, (void *device), (device), return device_data;)
INPUT(void, libinput_device_set_user_data, (void *device, void *data), (device, data), device_data = data;)
INPUT(int, libinput_device_get_size, (void *device, double *w, double *h), (device, w, h), *w = *h = 0; return -1;)
INPUT(void *, libinput_device_ref, (void *device), (device), return device;)
INPUT(const char *, libinput_config_status_to_str, (int status), (status), return "Success";)
INPUT(double, libinput_device_config_accel_get_speed, (void *device), (device), return 0;)
INPUT(double, libinput_device_config_accel_get_default_speed, (void *device), (device), return 0;)
INPUT(int, libinput_device_config_accel_set_speed, (void *device, double speed), (device, speed), return 0;)
//settings of the mouse: the host takes care of them. None of these has more arguments
#define NOTHING(name) INPUT(long, name, (long a, long b, long c), (a, b, c), return 0;)
NOTHING(libinput_udev_assign_seat)
NOTHING(libinput_device_get_output_name)
EVENT(int, libinput_event_pointer_get_axis_source, event && 1) //1: a wheel
NOTHING(libinput_device_config_accel_get_profile)
NOTHING(libinput_device_config_dwt_get_default_enabled)
NOTHING(libinput_device_config_dwt_get_enabled)
NOTHING(libinput_device_config_dwtp_is_available)
NOTHING(libinput_device_config_dwtp_get_enabled)
NOTHING(libinput_device_config_dwtp_get_default_enabled)
NOTHING(libinput_device_config_dwtp_set_enabled)
NOTHING(libinput_device_config_left_handed_get)
NOTHING(libinput_device_config_left_handed_get_default)
NOTHING(libinput_device_config_middle_emulation_get_default_enabled)
NOTHING(libinput_device_config_middle_emulation_get_enabled)
NOTHING(libinput_device_config_scroll_get_button)
NOTHING(libinput_device_config_scroll_get_button_lock)
NOTHING(libinput_device_config_scroll_get_default_button)
NOTHING(libinput_device_config_scroll_get_default_button_lock)
NOTHING(libinput_device_config_scroll_get_default_natural_scroll_enabled)
NOTHING(libinput_device_config_send_events_get_default_mode)
NOTHING(libinput_device_config_send_events_get_mode)
NOTHING(libinput_device_config_tap_get_button_map)
NOTHING(libinput_device_config_tap_get_default_drag_enabled)
NOTHING(libinput_device_config_tap_get_default_drag_lock_enabled)
NOTHING(libinput_device_config_tap_get_default_enabled)
NOTHING(libinput_device_config_tap_get_drag_enabled)
NOTHING(libinput_device_config_tap_get_drag_lock_enabled)
NOTHING(libinput_device_config_tap_get_enabled)
NOTHING(libinput_device_config_calibration_get_matrix)
NOTHING(libinput_device_config_rotation_is_available)
NOTHING(libinput_device_config_rotation_set_angle)
NOTHING(libinput_device_config_3fg_drag_get_finger_count)
NOTHING(libinput_device_config_3fg_drag_set_enabled)
NOTHING(libinput_device_config_3fg_drag_get_enabled)
NOTHING(libinput_device_config_3fg_drag_get_default_enabled)
NOTHING(libinput_device_config_click_set_clickfinger_button_map)
NOTHING(libinput_device_config_click_get_clickfinger_button_map)
NOTHING(libinput_device_config_click_get_default_clickfinger_button_map)
NOTHING(libinput_log_set_handler)
NOTHING(libinput_log_set_priority)
NOTHING(libinput_resume)
NOTHING(libinput_suspend)
NOTHING(libinput_unref)
NOTHING(libinput_device_unref)
NOTHING(libinput_device_led_update)
NOTHING(libinput_device_get_id_vendor)
NOTHING(libinput_device_get_id_product)
NOTHING(libinput_device_get_id_bustype)
NOTHING(libinput_device_get_device_group)
NOTHING(libinput_plugin_system_append_default_paths)
NOTHING(libinput_plugin_system_append_path)
NOTHING(libinput_plugin_system_load_plugins)
NOTHING(libinput_device_config_accel_get_default_profile)
NOTHING(libinput_device_config_calibration_has_matrix)
NOTHING(libinput_device_config_calibration_get_default_matrix)
NOTHING(libinput_device_config_calibration_set_matrix)
NOTHING(libinput_device_config_click_get_default_method)
NOTHING(libinput_device_config_dwt_set_enabled)
NOTHING(libinput_device_config_left_handed_set)
NOTHING(libinput_device_config_middle_emulation_is_available)
NOTHING(libinput_device_config_middle_emulation_set_enabled)
NOTHING(libinput_device_config_scroll_get_default_method)
NOTHING(libinput_device_config_scroll_get_method)
NOTHING(libinput_device_config_scroll_get_methods)
NOTHING(libinput_device_config_scroll_get_natural_scroll_enabled)
NOTHING(libinput_device_config_scroll_set_button)
NOTHING(libinput_device_config_scroll_set_button_lock)
NOTHING(libinput_device_config_scroll_set_method)
NOTHING(libinput_device_config_scroll_set_natural_scroll_enabled)
NOTHING(libinput_device_config_tap_get_default_button_map)
NOTHING(libinput_device_config_tap_set_button_map)
NOTHING(libinput_device_config_tap_set_drag_enabled)
NOTHING(libinput_device_config_tap_set_drag_lock_enabled)
NOTHING(libinput_device_config_tap_set_enabled)
NOTHING(libinput_device_config_accel_is_available)
NOTHING(libinput_device_config_accel_get_profiles)
NOTHING(libinput_device_config_accel_set_profile)
NOTHING(libinput_device_config_click_get_method)
NOTHING(libinput_device_config_click_get_methods)
NOTHING(libinput_device_config_click_set_method)
NOTHING(libinput_device_config_dwt_is_available)
NOTHING(libinput_device_config_left_handed_is_available)
NOTHING(libinput_device_config_scroll_has_natural_scroll)
NOTHING(libinput_device_config_send_events_get_modes)
NOTHING(libinput_device_config_send_events_set_mode)
NOTHING(libinput_device_config_tap_get_finger_count)

//libdrm. What concerns the GPU goes to the real device, and the monitor is answered here. The structures have to look like the ones in xf86drm.h and xf86drmMode.h
static int real_fd(int fd) {
  return fd >= 0 && fd == screen ? gpu : fd;
}
static int is_software(int fd) { //the graphics driver makes copies of the number, so compare the file
  struct stat a, b;
  return software && fd >= 0 && (fd == screen || (!fstat(fd, &a) && S_ISCHR(a.st_mode) && !fstat(gpu, &b) && a.st_rdev == b.st_rdev));
}
static void *map(void *address, size_t length, int protection, int flags, int fd, off64_t offset) {
#ifdef SYS_mmap2 //32-bit
  return (void *)syscall(SYS_mmap2, address, length, protection, flags, is_software(fd) ? memory : fd, (long)(offset >> 12));
#else
  return (void *)syscall(SYS_mmap, address, length, protection, flags, is_software(fd) ? memory : fd, offset);
#endif
}
void *mmap(void *address, size_t length, int protection, int flags, int fd, off_t offset) { return map(address, length, protection, flags, fd, offset); }
void *mmap64(void *address, size_t length, int protection, int flags, int fd, off64_t offset) { return map(address, length, protection, flags, fd, offset); }

static int software_cap(uint64_t capability, uint64_t *value) {
  *value = capability == DRM_CAP_DUMB_BUFFER || capability == DRM_CAP_TIMESTAMP_MONOTONIC || capability == DRM_CAP_CRTC_IN_VBLANK_EVENT;
  return 0;
}
static int software_ioctl(unsigned long request, void *data) { //what a graphics card without 3D can do
  static uint32_t next_handle = 1;
  LOCK
  if (request == DRM_IOCTL_MODE_CREATE_DUMB) {
    struct drm_mode_create_dumb *wanted = data;
    wanted->pitch = (wanted->width * ((wanted->bpp + 7) / 8) + 63) & ~63;
    wanted->size = ((uint64_t)wanted->pitch * wanted->height + 65535) & ~65535ull;
    uint64_t offset = 0;
    struct dumb **place = &dumbs;
    for (; *place && offset + wanted->size > (*place)->offset; place = &(*place)->next)
      offset = (*place)->offset + (*place)->size;
    if (offset + wanted->size > MEMORY)
      return errno = ENOMEM, -1;
    struct dumb *dumb = malloc(sizeof(*dumb));
    *dumb = (struct dumb){*place, wanted->handle = next_handle++, offset, wanted->size};
    *place = dumb;
    return 0;
  }
  if (request == DRM_IOCTL_GET_CAP)
    return software_cap(((struct drm_get_cap *)data)->capability, (uint64_t *)&((struct drm_get_cap *)data)->value);
  if (request != DRM_IOCTL_MODE_MAP_DUMB && request != DRM_IOCTL_MODE_DESTROY_DUMB && request != DRM_IOCTL_GEM_CLOSE)
    return errno = EINVAL, -1;
  struct dumb **place = &dumbs, *dumb; //the handle is the first number in all three
  while (*place && (*place)->handle != *(uint32_t *)data)
    place = &(*place)->next;
  if (!(dumb = *place))
    return errno = ENOENT, -1;
  if (request == DRM_IOCTL_MODE_MAP_DUMB) {
    ((struct drm_mode_map_dumb *)data)->offset = dumb->offset;
  } else {
    *place = dumb->next;
    if (fallocate(memory, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, dumb->offset, dumb->size)) {}
    free(dumb);
  }
  return 0;
}
int drmModeCreateDumbBuffer(int fd, uint32_t w, uint32_t h, uint32_t bpp, uint32_t flags, uint32_t *handle, uint32_t *pitch, uint64_t *size) {
  if (!is_software(fd))
    return REAL(drmModeCreateDumbBuffer)(real_fd(fd), w, h, bpp, flags, handle, pitch, size);
  struct drm_mode_create_dumb wanted = {.width = w, .height = h, .bpp = bpp};
  int result = software_ioctl(DRM_IOCTL_MODE_CREATE_DUMB, &wanted);
  *handle = wanted.handle, *pitch = wanted.pitch, *size = wanted.size;
  return result;
}
int drmModeMapDumbBuffer(int fd, uint32_t handle, uint64_t *offset) {
  struct drm_mode_map_dumb wanted = {.handle = handle};
  int result = is_software(fd) ? software_ioctl(DRM_IOCTL_MODE_MAP_DUMB, &wanted) : REAL(drmModeMapDumbBuffer)(real_fd(fd), handle, offset);
  if (is_software(fd))
    *offset = wanted.offset;
  return result;
}
int drmModeDestroyDumbBuffer(int fd, uint32_t handle) { return is_software(fd) ? software_ioctl(DRM_IOCTL_MODE_DESTROY_DUMB, &handle) : REAL(drmModeDestroyDumbBuffer)(real_fd(fd), handle); }

typedef struct {char **nodes; int available_nodes;} drm_device;
int drmGetDevices2(uint32_t flags, drm_device **devices, int max) {
  int count = REAL(drmGetDevices2)(flags, devices, max);
  if ((screen >= 0 || no_seat()) && devices && count > 0 && !(devices[0]->available_nodes & 1)) {
    strcpy(devices[0]->nodes[0], CARD);
    devices[0]->available_nodes |= 1;
  }
  return count;
}
//old versions of mesa want to know everything about the graphics card, even if they draw with the CPU. libdrm frees all of it at once
struct card {char **nodes; int available_nodes, bus; void *bus_info, *device_info; char *node[3], path[3][32], bus_name[512]; void *nothing[4];};
int drmGetDevice2(int fd, uint32_t flags, struct card **result) {
  if (!is_software(fd))
    return REAL(drmGetDevice2)(real_fd(fd), flags, result);
  struct card *new = calloc(1, sizeof(*new));
  *new = (struct card){.nodes = new->node, .available_nodes = 1, .bus = 2, .bus_info = new->bus_name, .device_info = new->nothing, .path = {CARD}, .bus_name = "vdesktop"}; //2: a platform device
  for (int i = 0; i < 3; i++)
    new->node[i] = new->path[i];
  *result = new;
  return 0;
}
int drmGetDevice(int fd, struct card **result) { return is_software(fd) ? drmGetDevice2(fd, 0, result) : REAL(drmGetDevice)(real_fd(fd), result); }
void *gbm_create_device(int fd) { return REAL(gbm_create_device)(real_fd(fd)); }
struct version {int major, minor, patch, name_length; char *name; int date_length; char *date; int description_length; char *description;};
void *drmGetVersion(int fd) {
  if (!is_software(fd))
    return REAL(drmGetVersion)(real_fd(fd));
  struct version *version = malloc(sizeof(*version)); //no driver has this name, so mesa uses the CPU
  *version = (struct version){1, 0, 0, 8, strdup("vdesktop"), 1, strdup("0"), 8, strdup("vdesktop")};
  return version;
}
char *drmGetRenderDeviceNameFromFd(int fd) { return REAL(drmGetRenderDeviceNameFromFd)(real_fd(fd)); }
int drmIoctl(int fd, unsigned long request, void *data) { return is_software(fd) ? software_ioctl(request, data) : REAL(drmIoctl)(real_fd(fd), request, data); }
int drmCommandWrite(int fd, unsigned long number, void *data, unsigned long size) { return REAL(drmCommandWrite)(real_fd(fd), number, data, size); }
int drmCommandWriteRead(int fd, unsigned long number, void *data, unsigned long size) { return REAL(drmCommandWriteRead)(real_fd(fd), number, data, size); }
int drmPrimeFDToHandle(int fd, int buffer, uint32_t *handle) { return REAL(drmPrimeFDToHandle)(real_fd(fd), buffer, handle); }
int drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *buffer) { return REAL(drmPrimeHandleToFD)(real_fd(fd), handle, flags, buffer); }
int drmCloseBufferHandle(int fd, uint32_t handle) { return is_software(fd) ? software_ioctl(DRM_IOCTL_GEM_CLOSE, &handle) : REAL(drmCloseBufferHandle)(real_fd(fd), handle); }
int drmSyncobjCreate(int fd, uint32_t flags, uint32_t *handle) { return REAL(drmSyncobjCreate)(real_fd(fd), flags, handle); }
int drmSyncobjDestroy(int fd, uint32_t handle) { return REAL(drmSyncobjDestroy)(real_fd(fd), handle); }
int drmSyncobjFDToHandle(int fd, int object, uint32_t *handle) { return REAL(drmSyncobjFDToHandle)(real_fd(fd), object, handle); }
int drmSyncobjImportSyncFile(int fd, uint32_t handle, int file) { return REAL(drmSyncobjImportSyncFile)(real_fd(fd), handle, file); }
int drmSyncobjExportSyncFile(int fd, uint32_t handle, int *file) { return REAL(drmSyncobjExportSyncFile)(real_fd(fd), handle, file); }
int drmSyncobjTimelineSignal(int fd, const uint32_t *handles, uint64_t *points, uint32_t count) { return REAL(drmSyncobjTimelineSignal)(real_fd(fd), handles, points, count); }
int drmSyncobjTimelineWait(int fd, uint32_t *handles, uint64_t *points, unsigned count, int64_t timeout, unsigned flags, uint32_t *first) {
  return REAL(drmSyncobjTimelineWait)(real_fd(fd), handles, points, count, timeout, flags, first);
}
int drmSyncobjTransfer(int fd, uint32_t to, uint64_t to_point, uint32_t from, uint64_t from_point, uint32_t flags) { return REAL(drmSyncobjTransfer)(real_fd(fd), to, to_point, from, from_point, flags); }
int drmSyncobjEventfd(int fd, uint32_t handle, uint64_t point, int event, uint32_t flags) { return REAL(drmSyncobjEventfd)(real_fd(fd), handle, point, event, flags); }

int drmSetClientCap(int fd, uint64_t capability, uint64_t value) { return real_fd(fd) == fd ? REAL(drmSetClientCap)(fd, capability, value) : 0; }
int drmGetCap(int fd, uint64_t capability, uint64_t *value) {
  if (is_software(fd))
    return software_cap(capability, value);
  if (real_fd(fd) == fd)
    return REAL(drmGetCap)(fd, capability, value);
  if (capability == DRM_CAP_TIMESTAMP_MONOTONIC || capability == DRM_CAP_ADDFB2_MODIFIERS || capability == DRM_CAP_CRTC_IN_VBLANK_EVENT)
    *value = 1;
  else if (REAL(drmGetCap)(real_fd(fd), capability, value))
    *value = 0; //questions about the monitor are errors here. A real one would say no, and SDL 2.30 gives up after an error
  return 0;
}

static void *copy(const void *data, size_t size) { //libdrm frees every part by itself
  return memcpy(malloc(size), data, size);
}
struct resources {int fb_count; uint32_t *fbs; int crtc_count; uint32_t *crtcs; int connector_count; uint32_t *connectors; int encoder_count; uint32_t *encoders, min_width, max_width, min_height, max_height;};
void *drmModeGetResources(int fd) {
  if (real_fd(fd) == fd)
    return REAL(drmModeGetResources)(fd);
  return copy(&(struct resources){0, NULL, 1, copy(&(uint32_t){CRTC}, 4), 1, copy(&(uint32_t){CONNECTOR}, 4), 1, copy(&(uint32_t){ENCODER}, 4), 1, 16384, 1, 16384}, sizeof(struct resources));
}
struct connector {uint32_t id, encoder, type, type_id; int connected; uint32_t mm_width, mm_height; int subpixel, mode_count; void *modes; int property_count; uint32_t *properties; uint64_t *values; int encoder_count; uint32_t *encoders;};
void *drmModeGetConnector(int fd, uint32_t id) {
  LOCK
  if (real_fd(fd) == fd)
    return REAL(drmModeGetConnector)(fd, id);
  struct drm_mode_modeinfo mode = get_mode();
  return copy(&(struct connector){CONNECTOR, ENCODER, DRM_MODE_CONNECTOR_VIRTUAL, 1, 1, width * 254 / 960, height * 254 / 960, 1, 1, copy(&mode, sizeof(mode)), 1, copy(&(uint32_t){PROPERTY + CONNECTOR_CRTC}, 4), copy(&values[CONNECTOR_CRTC], 8), 1, copy(&(uint32_t){ENCODER}, 4)},
    sizeof(struct connector));
}
void *drmModeGetConnectorCurrent(int fd, uint32_t id) { return real_fd(fd) == fd ? REAL(drmModeGetConnectorCurrent)(fd, id) : drmModeGetConnector(fd, id); }
void *drmModeGetEncoder(int fd, uint32_t id) { //number, type, crtc, possible crtcs, possible clones
  return real_fd(fd) == fd ? REAL(drmModeGetEncoder)(fd, id) : copy((uint32_t[]){ENCODER, DRM_MODE_ENCODER_VIRTUAL, CRTC, 1, 0}, 20);
}
struct crtc {uint32_t id, buffer, x, y, width, height; int valid; struct drm_mode_modeinfo mode; int gamma;};
void *drmModeGetCrtc(int fd, uint32_t id) {
  LOCK
  return real_fd(fd) == fd ? REAL(drmModeGetCrtc)(fd, id) : copy(&(struct crtc){.id = CRTC, .width = width, .height = height, .valid = 1, .mode = get_mode()}, sizeof(struct crtc));
}
struct planes {uint32_t count, *planes;};
void *drmModeGetPlaneResources(int fd) {
  return real_fd(fd) == fd ? REAL(drmModeGetPlaneResources)(fd) : copy(&(struct planes){1, copy(&(uint32_t){PLANE}, 4)}, sizeof(struct planes));
}
struct plane {uint32_t format_count, *formats, id, crtc, fb, crtc_x, crtc_y, x, y, possible_crtcs, gamma;};
void *drmModeGetPlane(int fd, uint32_t id) {
  LOCK
  if (real_fd(fd) == fd)
    return REAL(drmModeGetPlane)(fd, id);
  return copy(&(struct plane){.format_count = LENGTH(formats), .formats = copy(formats, sizeof(formats)), .id = PLANE, .crtc = values[PLANE_CRTC], .fb = values[PLANE_FB], .possible_crtcs = 1}, sizeof(struct plane));
}
struct object_properties {uint32_t count, *ids; uint64_t *values;};
void *drmModeObjectGetProperties(int fd, uint32_t object, uint32_t type) {
  LOCK
  if (real_fd(fd) == fd)
    return REAL(drmModeObjectGetProperties)(fd, object, type);
  struct object_properties result = {0, malloc(PROPERTIES * 4), malloc(PROPERTIES * 8)};
  for (int i = 0; i < PROPERTIES; i++) {
    if (properties[i].object != object || (software && i == PLANE_FORMATS))
      continue;
    result.ids[result.count] = PROPERTY + i;
    result.values[result.count++] = values[i];
  }
  return copy(&result, sizeof(result));
}
struct property {uint32_t id, flags; char name[DRM_PROP_NAME_LEN]; int value_count; uint64_t *values; int enum_count; void *enums; int blob_count; uint32_t *blobs;};
void *drmModeGetProperty(int fd, uint32_t id) {
  if (real_fd(fd) == fd)
    return REAL(drmModeGetProperty)(fd, id);
  if (id < PROPERTY || id >= PROPERTY + PROPERTIES)
    return NULL;
  struct property property = {.id = id, .flags = properties[id - PROPERTY].flags};
  strcpy(property.name, properties[id - PROPERTY].name);
  if (property.flags & (DRM_MODE_PROP_RANGE | DRM_MODE_PROP_SIGNED_RANGE)) { //smallest and biggest value
    property.value_count = 2;
    property.values = copy((uint64_t[]){property.flags & DRM_MODE_PROP_RANGE ? 0 : (uint64_t)INT32_MIN, id == PROPERTY + CRTC_ACTIVE ? 1 : property.flags & DRM_MODE_PROP_RANGE ? UINT32_MAX : INT32_MAX}, 16);
  }
  if (id == PROPERTY + PLANE_TYPE) {
    struct drm_mode_property_enum types[] = {{0, "Overlay"}, {1, "Primary"}, {2, "Cursor"}};
    property.enum_count = 3;
    property.enums = copy(types, sizeof(types));
  }
  return copy(&property, sizeof(property));
}
struct property_blob {uint32_t id, length; void *data;};
void *drmModeGetPropertyBlob(int fd, uint32_t id) {
  LOCK
  if (real_fd(fd) == fd)
    return REAL(drmModeGetPropertyBlob)(fd, id);
  for (struct blob *blob = blobs; blob; blob = blob->next)
    if (blob->id == id)
      return copy(&(struct property_blob){id, blob->length, copy(blob->data, blob->length)}, sizeof(struct property_blob));
  return NULL;
}
int drmModeCreatePropertyBlob(int fd, const void *data, size_t size, uint32_t *id) {
  LOCK
  if (real_fd(fd) == fd)
    return REAL(drmModeCreatePropertyBlob)(fd, data, size, id);
  *id = add_blob(data, size);
  return 0;
}
int drmModeDestroyPropertyBlob(int fd, uint32_t id) {
  LOCK
  if (real_fd(fd) == fd)
    return REAL(drmModeDestroyPropertyBlob)(fd, id);
  for (struct blob **blob = &blobs; *blob; blob = &(*blob)->next) {
    if ((*blob)->id != id)
      continue;
    struct blob *old = *blob;
    *blob = old->next;
    free(old->data);
    free(old);
    break;
  }
  return 0;
}
int drmModeSetCursor(int fd, uint32_t crtc, uint32_t handle, uint32_t w, uint32_t h) { return real_fd(fd) == fd ? REAL(drmModeSetCursor)(fd, crtc, handle, w, h) : -ENXIO; }
int drmModeSetCursor2(int fd, uint32_t crtc, uint32_t handle, uint32_t w, uint32_t h, int x, int y) { return real_fd(fd) == fd ? REAL(drmModeSetCursor2)(fd, crtc, handle, w, h, x, y) : -ENXIO; }
int drmModeMoveCursor(int fd, uint32_t crtc, int x, int y) { return real_fd(fd) == fd ? REAL(drmModeMoveCursor)(fd, crtc, x, y) : -ENXIO; }

//pictures: the memory stays where it is, and the host gets access to it
int drmModeAddFB2WithModifiers(int fd, uint32_t w, uint32_t h, uint32_t format, const uint32_t handles[4], const uint32_t strides[4], const uint32_t offsets[4], const uint64_t modifier[4], uint32_t *id, uint32_t flags) {
  LOCK
  if (real_fd(fd) == fd)
    return REAL(drmModeAddFB2WithModifiers)(fd, w, h, format, handles, strides, offsets, modifier, id, flags);
  if (software) {
    struct dumb *dumb = dumbs;
    while (dumb && dumb->handle != handles[0])
      dumb = dumb->next;
    if (!dumb || (format != formats[0] && format != formats[1]))
      return -EINVAL;
    struct picture *picture = malloc(sizeof(*picture));
    *picture = (struct picture){pictures, *id = new_id(), w, h};
    pictures = picture;
    SEND(POOL, 0, picture->id, dumb->offset + offsets[0], w, h, strides[0], 1); //1: ignore transparency
    return 0;
  }
  uint64_t kind = modifier ? modifier[0] : DRM_FORMAT_MOD_INVALID;
  uint32_t i = 0;
  while (i < modifier_count && (modifiers[i].modifier != kind || !(modifiers[i].formats & (format == formats[0] ? 1 : format == formats[1] ? 2 : 0))))
    i++;
  if (i == modifier_count) //the host would end the connection
    return -EINVAL;
  uint32_t parameters = new_id();
  SEND(DMABUF, 1, parameters);
  for (int plane = 0; plane < 4 && handles[plane]; plane++) {
    int buffer;
    if (REAL(drmPrimeHandleToFD)(gpu, handles[plane], DRM_CLOEXEC, &buffer)) {
      SEND(parameters, 0);
      return -EINVAL;
    }
    send_host(parameters, 1, (uint32_t[]){plane, offsets[plane], strides[plane], kind >> 32, kind}, 5, buffer);
    close(buffer);
  }
  struct picture *picture = malloc(sizeof(*picture));
  *picture = (struct picture){pictures, new_id(), w, h};
  pictures = picture;
  SEND(parameters, 3, *id = picture->id, w, h, format, 0);
  send_host(parameters, 0, NULL, 0, -1);
  return 0;
}
int drmModeAddFB2(int fd, uint32_t w, uint32_t h, uint32_t format, const uint32_t handles[4], const uint32_t strides[4], const uint32_t offsets[4], uint32_t *id, uint32_t flags) {
  return real_fd(fd) == fd ? REAL(drmModeAddFB2)(fd, w, h, format, handles, strides, offsets, id, flags) : drmModeAddFB2WithModifiers(fd, w, h, format, handles, strides, offsets, NULL, id, flags);
}
int drmModeAddFB(int fd, uint32_t w, uint32_t h, uint8_t depth, uint8_t bpp, uint32_t stride, uint32_t handle, uint32_t *id) {
  if (real_fd(fd) == fd)
    return REAL(drmModeAddFB)(fd, w, h, depth, bpp, stride, handle, id);
  return bpp == 32 ? drmModeAddFB2(fd, w, h, formats[depth == 32], (uint32_t[4]){handle}, (uint32_t[4]){stride}, (uint32_t[4]){0}, id, 0) : -EINVAL;
}
static struct picture **find_picture(uint32_t id) {
  struct picture **picture = &pictures;
  while (*picture && (*picture)->id != id)
    picture = &(*picture)->next;
  return picture;
}
int drmModeRmFB(int fd, uint32_t id) {
  LOCK
  if (real_fd(fd) == fd)
    return REAL(drmModeRmFB)(fd, id);
  struct picture **place = find_picture(id), *picture = *place;
  if (!picture)
    return -ENOENT;
  *place = picture->next;
  free(picture);
  send_host(id, 0, NULL, 0, -1);
  return 0;
}
int drmModeCloseFB(int fd, uint32_t id) { return real_fd(fd) == fd ? REAL(drmModeCloseFB)(fd, id) : drmModeRmFB(fd, id); }

//show one of them. A request is a list of new values for the properties
struct request {int count, room; struct {uint32_t object, property; uint64_t value;} *list;};
void *drmModeAtomicAlloc(void) { return calloc(1, sizeof(struct request)); }
void drmModeAtomicFree(struct request *request) {
  if (request)
    free(request->list);
  free(request);
}
int drmModeAtomicGetCursor(const struct request *request) { return request->count; }
void drmModeAtomicSetCursor(struct request *request, int count) { request->count = count; }
int drmModeAtomicAddProperty(struct request *request, uint32_t object, uint32_t property, uint64_t value) {
  if (request->count == request->room)
    request->list = realloc(request->list, (request->room += 32) * sizeof(*request->list));
  request->list[request->count].object = object;
  request->list[request->count].property = property;
  request->list[request->count].value = value;
  return ++request->count;
}
int drmModeAtomicCommit(int fd, const struct request *request, uint32_t flags, void *data) {
  LOCK
  if (real_fd(fd) == fd) {
    void *real = REAL(drmModeAtomicAlloc)();
    for (int i = 0; i < request->count; i++)
      REAL(drmModeAtomicAddProperty)(real, request->list[i].object, request->list[i].property, request->list[i].value);
    int result = REAL(drmModeAtomicCommit)(fd, real, flags, data);
    REAL(drmModeAtomicFree)(real);
    return result;
  }
  uint64_t new[PROPERTIES];
  memcpy(new, values, sizeof(new));
  for (int i = 0; i < request->count; i++) {
    uint32_t property = request->list[i].property - PROPERTY;
    if (property >= PROPERTIES || properties[property].object != request->list[i].object)
      return -ENOENT;
    new[property] = request->list[i].value;
  }
  struct picture *picture = *find_picture(new[PLANE_FB]);
  if (new[PLANE_FB] && !picture)
    return -ENOENT;
  //only one picture that fills the screen
  if (picture && (new[SRC_X] || new[SRC_Y] || new[CRTC_X] || new[CRTC_Y] || new[SRC_W] != (uint64_t)picture->width << 16 || new[SRC_H] != (uint64_t)picture->height << 16
      || new[CRTC_W] != picture->width || new[CRTC_H] != picture->height))
    return -EINVAL;
  if (flags & DRM_MODE_ATOMIC_TEST_ONLY)
    return 0;
  if (flip_waits && flags & DRM_MODE_ATOMIC_NONBLOCK)
    return -EBUSY;
  memcpy(values, new, sizeof(new));
  if (picture) {
    SEND(SURFACE, 1, picture->id, 0, 0);
    SEND(SURFACE, 9, 0, 0, picture->width, picture->height);
    //programs without a session may not notice that the window has another size now. A real monitor would show their whole picture too
    int scale = can_scale && no_seat();
    if (scale)
      SEND(VIEWPORT, 2, width, height);
    SEND(SHELL_SURFACE, 3, 0, 0, scale ? (uint32_t)width : picture->width, scale ? (uint32_t)height : picture->height); //or else some hosts keep an old size, and ignore clicks outside of it
  }
  //without these flags, the program wants to continue when the picture is on the screen
  int wait = no_seat() && picture && !(flags & (DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT));
  if (wait && !frame_id)
    SEND(SURFACE, 3, frame_id = new_id());
  if (flags & DRM_MODE_PAGE_FLIP_EVENT) {
    flip_waits = 1;
    flip_data = data;
    if (!frame_id)
      SEND(SURFACE, 3, frame_id = new_id());
    timerfd_settime(timer, 0, &(struct itimerspec){.it_value.tv_nsec = 250000000}, NULL);
  }
  send_host(SURFACE, 6, NULL, 0, -1);
  for (int i = 0; wait && frame_id && i < 100; i++) { //a hidden window gets 10 pictures per second
    pthread_mutex_unlock(&mutex);
    usleep(1000);
    pthread_mutex_lock(&mutex);
  }
  return 0;
}

//the older way to do the same, without properties
static int show(int fd, uint32_t id, uint32_t flags, void *data) {
  LOCK
  struct picture *picture = *find_picture(id);
  if (!picture)
    return -ENOENT;
  struct request request = {0};
  const uint64_t wanted[][2] = {{PLANE_FB, id}, {PLANE_CRTC, CRTC}, {SRC_X, 0}, {SRC_Y, 0}, {SRC_W, (uint64_t)picture->width << 16}, {SRC_H, (uint64_t)picture->height << 16}, {CRTC_X, 0}, {CRTC_Y, 0}, {CRTC_W, picture->width}, {CRTC_H, picture->height}};
  for (unsigned i = 0; i < LENGTH(wanted); i++)
    drmModeAtomicAddProperty(&request, PLANE, PROPERTY + wanted[i][0], wanted[i][1]);
  int result = drmModeAtomicCommit(fd, &request, flags, data);
  free(request.list);
  return result;
}
int drmModeSetCrtc(int fd, uint32_t crtc, uint32_t picture, uint32_t x, uint32_t y, uint32_t *connectors, int count, void *mode) {
  if (real_fd(fd) == fd)
    return REAL(drmModeSetCrtc)(fd, crtc, picture, x, y, connectors, count, mode);
  return picture && mode ? show(fd, picture, DRM_MODE_ATOMIC_NONBLOCK, NULL) : 0;
}
int drmModePageFlip(int fd, uint32_t crtc, uint32_t picture, uint32_t flags, void *data) {
  if (real_fd(fd) == fd)
    return REAL(drmModePageFlip)(fd, crtc, picture, flags, data);
  return show(fd, picture, (flags & DRM_MODE_PAGE_FLIP_EVENT) | DRM_MODE_ATOMIC_NONBLOCK, data);
}
int drmModeObjectSetProperty(int fd, uint32_t object, uint32_t type, uint32_t property, uint64_t value) {
  return real_fd(fd) == fd ? REAL(drmModeObjectSetProperty)(fd, object, type, property, value) : 0;
}
int drmCrtcGetSequence(int fd, uint32_t crtc, uint64_t *number, uint64_t *time) {
  if (real_fd(fd) == fd)
    return REAL(drmCrtcGetSequence)(fd, crtc, number, time);
  uint64_t now = now_usec();
  *number = now * 60 / 1000000;
  *time = now * 1000;
  return 0;
}
int drmSetMaster(int fd) { return real_fd(fd) == fd ? REAL(drmSetMaster)(fd) : 0; }
int drmDropMaster(int fd) { return real_fd(fd) == fd ? REAL(drmDropMaster)(fd) : 0; }
int drmModeCreateLease(int fd, const uint32_t *objects, int count, int flags, uint32_t *lessee) { //wlroots gets another number for the same device with this, to make its pictures
  if (real_fd(fd) == fd)
    return REAL(drmModeCreateLease)(fd, objects, count, flags, lessee);
  return is_software(fd) || count ? -EOPNOTSUPP : (*lessee = 1, fcntl(real_fd(fd), F_DUPFD_CLOEXEC, 0));
}
int drmIsKMS(int fd) { return real_fd(fd) == fd ? REAL(drmIsKMS)(fd) : 1; }
int drmIsMaster(int fd) { return real_fd(fd) == fd ? REAL(drmIsMaster)(fd) : 1; }
int drmGetMagic(int fd, uint32_t *magic) { return real_fd(fd) == fd ? REAL(drmGetMagic)(fd, magic) : (*magic = 1, 0); }
int drmAuthMagic(int fd, uint32_t magic) { return real_fd(fd) == fd ? REAL(drmAuthMagic)(fd, magic) : 0; }
char *drmGetDeviceNameFromFd(int fd) { return real_fd(fd) == fd ? REAL(drmGetDeviceNameFromFd)(fd) : strdup(CARD); }
char *drmGetDeviceNameFromFd2(int fd) { return real_fd(fd) == fd ? REAL(drmGetDeviceNameFromFd2)(fd) : strdup(CARD); }

struct handlers {int version; void (*vblank)(), (*flip)(int, unsigned, unsigned, unsigned, void *), (*flip2)(int, unsigned, unsigned, unsigned, unsigned, void *);};
int drmHandleEvent(int fd, struct handlers *handlers) {
  if (real_fd(fd) == fd)
    return REAL(drmHandleEvent)(fd, handlers);
  pthread_mutex_lock(&mutex);
  uint64_t expired = 0;
  int gone = receive(0) < 0;
  if (read(timer, &expired, 8) != 8)
    expired = 0;
  int shown = flip_waits && (!frame_id || expired || gone);
  void *done = flip_data;
  if (shown)
    flip_waits = 0;
  pthread_mutex_unlock(&mutex);
  if (shown) {
    uint64_t now = now_usec();
    timerfd_settime(timer, 0, &(struct itimerspec){0}, NULL);
    sequence++;
    if (handlers->version >= 3 && handlers->flip2)
      handlers->flip2(fd, sequence, now / 1000000, now % 1000000, CRTC, done);
    else if (handlers->version >= 2 && handlers->flip)
      handlers->flip(fd, sequence, now / 1000000, now % 1000000, done);
  }
  return 0;
}
