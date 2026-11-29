// Copyright 2015-2016 Espressif Systems (Shanghai) PTE LTD
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at

//   http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

/* --- FreeRTOS (Original) Includes --- */
// #include <freertos/FreeRTOS.h>
// #include <freertos/timers.h>
// #include <freertos/task.h>
// #include <freertos/queue.h>

//Nes stuff wants to define this as well...
#undef false
#undef true
#undef bool

#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <errno.h>
#include <dlfcn.h>
#include <noftypes.h>
#include <bitmap.h>
#include <nofconfig.h>
#include <event.h>
#include <gui.h>
#include <log.h>
#include <nes.h>
#include <nes_pal.h>
#include <nesinput.h>
#include <osd.h>

/* --- ESP32 (Original) Driver Includes --- */
// #include "driver/i2s.h"
// #include "sdkconfig.h"
// #include <psxcontroller.h>
// #include <spi_lcd.h> // Replaced by fb.h

/* --- RV1103 (New) Linux Includes --- */
#include <pthread.h>
#include <unistd.h> // for usleep
#include "fb.h"       // Your Framebuffer driver
#include "input.h"    // Your evdev input driver

/******** RV1103 Globals for Video Thread ********/
static pthread_mutex_t vid_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t vid_cond = PTHREAD_COND_INITIALIZER;
static bitmap_t* g_bmp = NULL; // 用一个全局变量做队列

/******** Include END ********/

#define DEFAULT_SAMPLERATE  22100
#define DEFAULT_FRAGSIZE   128

#define SCREEN_WIDTH 320
#define SCREEN_HEIGHT 240

#define DEFAULT_WIDTH    256
#define DEFAULT_HEIGHT    NES_VISIBLE_HEIGHT

/*
** Timer (Replaced with PThread)
*/

// Original FreeRTOS timer handle
// TimerHandle_t timer;

typedef struct {
  void (*func)(void);
  int frequency;
} timer_param_t;

static void* timer_thread_func(void* arg) {
  timer_param_t* param = (timer_param_t*)arg;
  int delay_us = 1000000 / param->frequency;

  while (1) {
    param->func(); // <-- 调用 Nofrendo 核心的 "CPU 心跳"
    usleep(delay_us); // <-- 睡眠，模拟 60Hz
  }
  return NULL;
}

//Seemingly, this will be called only once. Should call func with a freq of frequency,
int osd_installtimer(int frequency, void *func, int funcsize, void *counter, int countersize) {
  printf("OSD Linux: Installing timer at %d Hz\n", frequency);
  
  // 我们必须把参数打包传给新线程
  static timer_param_t param; // static 确保它在函数返回后依然有效
  param.func = (void (*)(void))func;
  param.frequency = frequency;

  pthread_t timer_thread;
  pthread_create(&timer_thread, NULL, timer_thread_func, &param);
  
  return 0; 
}

/*
** Audio (ALSA playback for Card1)
*/

typedef struct _snd_pcm snd_pcm_t;
typedef struct _snd_pcm_hw_params snd_pcm_hw_params_t;
typedef unsigned long snd_pcm_uframes_t;
typedef long snd_pcm_sframes_t;

#define SND_PCM_STREAM_PLAYBACK 0
#define SND_PCM_ACCESS_RW_INTERLEAVED 3
#define SND_PCM_FORMAT_S16_LE 2

static void (*audio_callback)(void *buffer, int length) = NULL;
static pthread_mutex_t audio_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t audio_cond = PTHREAD_COND_INITIALIZER;
static pthread_t audio_thread;
static bool audio_running = false;
static bool audio_thread_created = false;
static bool alsa_available = false;
static void *alsa_handle = NULL;
static snd_pcm_t *pcm_handle = NULL;
static int audio_sample_rate = DEFAULT_SAMPLERATE;
static int audio_bits = 16;
static int audio_channels = 1;
static int audio_frames_per_buffer = DEFAULT_FRAGSIZE;
static int16_t *audio_frame = NULL;

static int (*snd_pcm_open_p)(snd_pcm_t **, const char *, int, int) = NULL;
static int (*snd_pcm_close_p)(snd_pcm_t *) = NULL;
static int (*snd_pcm_hw_params_malloc_p)(snd_pcm_hw_params_t **) = NULL;
static void (*snd_pcm_hw_params_free_p)(snd_pcm_hw_params_t *) = NULL;
static int (*snd_pcm_hw_params_any_p)(snd_pcm_t *, snd_pcm_hw_params_t *) = NULL;
static int (*snd_pcm_hw_params_set_access_p)(snd_pcm_t *, snd_pcm_hw_params_t *, int) = NULL;
static int (*snd_pcm_hw_params_set_format_p)(snd_pcm_t *, snd_pcm_hw_params_t *, int) = NULL;
static int (*snd_pcm_hw_params_set_rate_near_p)(snd_pcm_t *, snd_pcm_hw_params_t *, unsigned int *, int *) = NULL;
static int (*snd_pcm_hw_params_set_channels_p)(snd_pcm_t *, snd_pcm_hw_params_t *, unsigned int) = NULL;
static int (*snd_pcm_hw_params_p)(snd_pcm_t *, snd_pcm_hw_params_t *) = NULL;
static int (*snd_pcm_hw_params_set_period_size_near_p)(snd_pcm_t *, snd_pcm_hw_params_t *, snd_pcm_uframes_t *, int *) = NULL;
static int (*snd_pcm_hw_params_set_buffer_size_near_p)(snd_pcm_t *, snd_pcm_hw_params_t *, snd_pcm_uframes_t *) = NULL;
static int (*snd_pcm_prepare_p)(snd_pcm_t *) = NULL;
static snd_pcm_sframes_t (*snd_pcm_writei_p)(snd_pcm_t *, const void *, snd_pcm_uframes_t) = NULL;
static const char *(*snd_strerror_p)(int) = NULL;

static bool alsa_load_symbols(void)
{
  const char *libs[] = {"libasound.so.2", "libasound.so", NULL};
  const char **libptr;

  for (libptr = libs; *libptr; ++libptr)
  {
    alsa_handle = dlopen(*libptr, RTLD_NOW);
    if (alsa_handle)
      break;
  }

  if (!alsa_handle)
  {
    printf("ALSA: could not load libasound (%s)\n", dlerror());
    return false;
  }

  snd_pcm_open_p = dlsym(alsa_handle, "snd_pcm_open");
  snd_pcm_close_p = dlsym(alsa_handle, "snd_pcm_close");
  snd_pcm_hw_params_malloc_p = dlsym(alsa_handle, "snd_pcm_hw_params_malloc");
  snd_pcm_hw_params_free_p = dlsym(alsa_handle, "snd_pcm_hw_params_free");
  snd_pcm_hw_params_any_p = dlsym(alsa_handle, "snd_pcm_hw_params_any");
  snd_pcm_hw_params_set_access_p = dlsym(alsa_handle, "snd_pcm_hw_params_set_access");
  snd_pcm_hw_params_set_format_p = dlsym(alsa_handle, "snd_pcm_hw_params_set_format");
  snd_pcm_hw_params_set_rate_near_p = dlsym(alsa_handle, "snd_pcm_hw_params_set_rate_near");
  snd_pcm_hw_params_set_channels_p = dlsym(alsa_handle, "snd_pcm_hw_params_set_channels");
  snd_pcm_hw_params_set_period_size_near_p = dlsym(alsa_handle, "snd_pcm_hw_params_set_period_size_near");
  snd_pcm_hw_params_set_buffer_size_near_p = dlsym(alsa_handle, "snd_pcm_hw_params_set_buffer_size_near");
  snd_pcm_hw_params_p = dlsym(alsa_handle, "snd_pcm_hw_params");
  snd_pcm_prepare_p = dlsym(alsa_handle, "snd_pcm_prepare");
  snd_pcm_writei_p = dlsym(alsa_handle, "snd_pcm_writei");
  snd_strerror_p = dlsym(alsa_handle, "snd_strerror");

  if (!snd_pcm_open_p || !snd_pcm_close_p || !snd_pcm_hw_params_malloc_p ||
      !snd_pcm_hw_params_free_p || !snd_pcm_hw_params_any_p ||
      !snd_pcm_hw_params_set_access_p || !snd_pcm_hw_params_set_format_p ||
      !snd_pcm_hw_params_set_rate_near_p || !snd_pcm_hw_params_set_channels_p ||
      !snd_pcm_hw_params_set_period_size_near_p || !snd_pcm_hw_params_set_buffer_size_near_p ||
      !snd_pcm_hw_params_p || !snd_pcm_prepare_p || !snd_pcm_writei_p ||
      !snd_strerror_p)
  {
    printf("ALSA: missing symbols in libasound\n");
    dlclose(alsa_handle);
    alsa_handle = NULL;
    return false;
  }

  return true;
}

static bool alsa_open_device(void)
{
  const char *device_names[] = {"hw:1,0", "plughw:1,0", NULL};
  const char **device;
  snd_pcm_hw_params_t *hw_params = NULL;
  unsigned int rate = (unsigned int) audio_sample_rate;
  int dir = 0;

  for (device = device_names; *device; ++device)
  {
    if (snd_pcm_open_p(&pcm_handle, *device, SND_PCM_STREAM_PLAYBACK, 0) != 0)
      continue;

    printf("ALSA: opened device %s\n", *device);

    if (snd_pcm_hw_params_malloc_p(&hw_params) < 0)
    {
      printf("ALSA: %s hw_params_malloc failed\n", *device);
      goto try_next;
    }

    if (snd_pcm_hw_params_any_p(pcm_handle, hw_params) < 0)
    {
      printf("ALSA: %s hw_params_any failed\n", *device);
      goto try_next;
    }

    if (snd_pcm_hw_params_set_access_p(pcm_handle, hw_params, SND_PCM_ACCESS_RW_INTERLEAVED) < 0)
    {
      printf("ALSA: %s set_access failed\n", *device);
      goto try_next;
    }

    if (snd_pcm_hw_params_set_format_p(pcm_handle, hw_params, SND_PCM_FORMAT_S16_LE) < 0)
    {
      printf("ALSA: %s set_format failed\n", *device);
      goto try_next;
    }

    if (snd_pcm_hw_params_set_rate_near_p(pcm_handle, hw_params, &rate, &dir) < 0)
    {
      printf("ALSA: %s set_rate_near failed\n", *device);
      goto try_next;
    }
    audio_sample_rate = rate;

    if (snd_pcm_hw_params_set_channels_p(pcm_handle, hw_params, (unsigned int) audio_channels) < 0)
    {
      printf("ALSA: %s set_channels failed\n", *device);
      goto try_next;
    }

    snd_pcm_uframes_t period_size = audio_frames_per_buffer;
    if (snd_pcm_hw_params_set_period_size_near_p(pcm_handle, hw_params, &period_size, &dir) < 0)
    {
      printf("ALSA: %s set_period_size_near failed\n", *device);
      goto try_next;
    }
    audio_frames_per_buffer = (int) period_size;

    snd_pcm_uframes_t buffer_size = period_size * 4;
    if (snd_pcm_hw_params_set_buffer_size_near_p(pcm_handle, hw_params, &buffer_size) < 0)
    {
      printf("ALSA: %s set_buffer_size_near failed\n", *device);
      goto try_next;
    }

    if (snd_pcm_hw_params_p(pcm_handle, hw_params) < 0)
    {
      printf("ALSA: %s hw_params failed\n", *device);
      goto try_next;
    }

    snd_pcm_hw_params_free_p(hw_params);
    hw_params = NULL;

    if (snd_pcm_prepare_p(pcm_handle) < 0)
    {
      printf("ALSA: %s prepare failed\n", *device);
      goto try_next;
    }

    return true;

try_next:
    if (hw_params)
    {
      snd_pcm_hw_params_free_p(hw_params);
      hw_params = NULL;
    }
    if (pcm_handle)
    {
      snd_pcm_close_p(pcm_handle);
      pcm_handle = NULL;
    }
    rate = (unsigned int) audio_sample_rate;
    continue;
  }

  printf("ALSA: Card1 not found or cannot configure device\n");
  return false;
}

static void *audio_thread_func(void *arg)
{
  while (1)
  {
    pthread_mutex_lock(&audio_mutex);
    while (audio_running && audio_callback == NULL)
      pthread_cond_wait(&audio_cond, &audio_mutex);

    if (!audio_running)
    {
      pthread_mutex_unlock(&audio_mutex);
      break;
    }
    pthread_mutex_unlock(&audio_mutex);

    audio_callback(audio_frame, audio_frames_per_buffer);

    if (alsa_available)
    {
      snd_pcm_sframes_t written = snd_pcm_writei_p(pcm_handle, audio_frame, (snd_pcm_uframes_t) audio_frames_per_buffer);
      if (written < 0)
      {
        int err = (int) written;
        printf("ALSA: playback error: %s\n", snd_strerror_p(err));
        if (snd_pcm_prepare_p(pcm_handle) < 0)
          printf("ALSA: prepare failed after underrun\n");
      }
      else if (written != audio_frames_per_buffer)
      {
        printf("ALSA: short write %ld/%d\n", (long) written, audio_frames_per_buffer);
      }
    }
    else
    {
      usleep((audio_frames_per_buffer * 1000000) / audio_sample_rate);
    }
  }

  return NULL;
}

void osd_setsound(void (*playfunc)(void *buffer, int length))
{
  pthread_mutex_lock(&audio_mutex);
  audio_callback = playfunc;
  pthread_cond_signal(&audio_cond);
  pthread_mutex_unlock(&audio_mutex);
}

static void osd_stopsound(void)
{
  pthread_mutex_lock(&audio_mutex);
  audio_running = false;
  pthread_cond_signal(&audio_cond);
  pthread_mutex_unlock(&audio_mutex);

  if (audio_thread_created)
    pthread_join(audio_thread, NULL);

  if (pcm_handle)
  {
    snd_pcm_close_p(pcm_handle);
    pcm_handle = NULL;
  }

  if (alsa_handle)
  {
    dlclose(alsa_handle);
    alsa_handle = NULL;
  }

  if (audio_frame)
  {
    free(audio_frame);
    audio_frame = NULL;
  }
}

static int osd_init_sound(void)
{
  audio_frame = malloc(audio_frames_per_buffer * sizeof(int16_t));
  if (!audio_frame)
  {
    printf("ALSA: audio frame allocation failed\n");
    return 0;
  }

  if (alsa_load_symbols() && alsa_open_device())
  {
    alsa_available = true;
    printf("ALSA: sound enabled on Card1\n");
  }
  else
  {
    printf("ALSA: falling back to silent audio mode\n");
    alsa_available = false;
  }

  audio_running = true;
  if (pthread_create(&audio_thread, NULL, audio_thread_func, NULL) == 0)
  {
    audio_thread_created = true;
  }
  else
  {
    printf("ALSA: failed to create audio thread\n");
    audio_running = false;
  }

  return 0;
}

void osd_getsoundinfo(sndinfo_t *info)
{
  info->sample_rate = DEFAULT_SAMPLERATE;
  info->bps = 16;
}
/* --- End Audio --- */


/*
** Video (Ported to PThread + Framebuffer)
*/

static int init(int width, int height);
static void shutdown(void);
static int set_mode(int width, int height);
static void set_palette(rgb_t *pal);
static void clear(uint8 color);
static bitmap_t *lock_write(void);
static void free_write(int num_dirties, rect_t *dirty_rects);
static void custom_blit(bitmap_t *bmp, int num_dirties, rect_t *dirty_rects);

// static char fb[1]; //dummy
static uint8_t ppu_frame_buffer[DEFAULT_WIDTH * DEFAULT_HEIGHT];

// Original FreeRTOS Queue
// QueueHandle_t vidQueue;

viddriver_t sdlDriver =
{
 "Simple DirectMedia Layer",     /* name */
 init,     /* init */
 shutdown,   /* shutdown */
 set_mode,   /* set_mode */
 set_palette,  /* set_palette */
 clear,     /* clear */
 lock_write,  /* lock_write */
 free_write,  /* free_write */
 custom_blit,  /* custom_blit */
 false     /* invalidate flag */
};


bitmap_t *myBitmap;

void osd_getvideoinfo(vidinfo_t *info)
{
 info->default_width = DEFAULT_WIDTH;
 info->default_height = DEFAULT_HEIGHT;
 info->driver = &sdlDriver;
}

/* flip between full screen and windowed */
void osd_togglefullscreen(int code)
{
}

/* initialise video */
static int init(int width, int height)
{
  return 0;
}

static void shutdown(void)
{
}

/* set a video mode */
static int set_mode(int width, int height)
{
 return 0;
}

uint16 myPalette[256];

/* copy nes palette over to hardware */
static void set_palette(rgb_t *pal)
{
  uint16 c;
  int i;
  for (i = 0; i < 256; i++)
  {
   c=(pal[i].b>>3)+((pal[i].g>>2)<<5)+((pal[i].r>>3)<<11);
   myPalette[i]=c;
  }
}

/* clear all frames to a particular color */
static void clear(uint8 color)
{
//  SDL_FillRect(mySurface, 0, color);
}

/* acquire the directbuffer for writing */
static bitmap_t *lock_write(void)
{
    // 1. 使用我们新的 "ppu_frame_buffer"
    // 2. 修正 stride (步长): 我们的缓冲区是 8-bit (uint8_t)，所以一行的字节数
    //    就是 DEFAULT_WIDTH (256)，而不是 DEFAULT_WIDTH*2 (512)。
    myBitmap = bmp_createhw(ppu_frame_buffer, DEFAULT_WIDTH, DEFAULT_HEIGHT, DEFAULT_WIDTH);
    return myBitmap;
}

/* release the resource */
static void free_write(int num_dirties, rect_t *dirty_rects)
{
 bmp_destroy(&myBitmap);
}

/* --- Original custom_blit (Producer) --- */
// static void custom_blit(bitmap_t *bmp, int num_dirties, rect_t *dirty_rects) {
// xQueueSend(vidQueue, &bmp, 0);
// do_audio_frame();
// }

/* --- RV1103 Linux custom_blit (Producer) --- */
static void custom_blit(bitmap_t *bmp, int num_dirties, rect_t *dirty_rects) {
  pthread_mutex_lock(&vid_mutex);

  // 如果上一帧还没画完，就丢弃这一帧（避免卡顿）
  if (g_bmp == NULL) { 
    g_bmp = bmp; // 把新帧放入队列
    pthread_cond_signal(&vid_cond); // 唤醒 videoTask_linux
  }

  pthread_mutex_unlock(&vid_mutex);

  // do_audio_frame(); // 声音被 stubbed, 注释掉
}

/* --- Original videoTask (Consumer) --- */
// static void videoTask(void *arg) {
// int x, y;
// bitmap_t *bmp=NULL;
// x = (320-DEFAULT_WIDTH)/2;
//   y = ((240-DEFAULT_HEIGHT)/2);
//   while(1) {
//   xQueueReceive(vidQueue, &bmp, portMAX_DELAY);
//   ili9341_write_frame(x, y, DEFAULT_WIDTH, DEFAULT_HEIGHT, (const uint8_t **)bmp->line);
// }
// }

/* --- RV1103 Linux videoTask_linux (Consumer) --- */
static void* videoTask_linux(void *arg) {
// 参数设置
    int screen_width = SCREEN_WIDTH;  // 你的屏幕宽度
    int screen_height = SCREEN_HEIGHT; // 你的屏幕高度
    int nes_width = DEFAULT_WIDTH; // 256
    int nes_height = DEFAULT_HEIGHT; // 可能是 224 或 240

    int x = (screen_width - DEFAULT_WIDTH) / 2; // 居中 (你的屏幕是 480x320)
    int y = (screen_height - DEFAULT_HEIGHT) / 2; // 居中

    printf("Centering NES (%dx%d) on screen (%dx%d) at offset (%d, %d)\n",
           nes_width, nes_height, screen_width, screen_height, x, y);

  while(1) {
    bitmap_t *bmp_to_draw = NULL;

    // --- 等待信号 ---
    pthread_mutex_lock(&vid_mutex);
    while (g_bmp == NULL) { // 循环检查，防止虚假唤醒
      pthread_cond_wait(&vid_cond, &vid_mutex);
    }
    bmp_to_draw = g_bmp;
    g_bmp = NULL; // 标记为已取走
    pthread_mutex_unlock(&vid_mutex);
    // --- 信号结束 ---

    if (bmp_to_draw) {
      // *** 这里调用你的 Framebuffer 驱动 ***
      // 注意：bmp->line 是一个 (uint8_t**)，它是一个指向行指针的数组
      fb_blit_lines(x, y, nes_width, nes_height, (uint8_t**)bmp_to_draw->line);
    }
  }
  return NULL;
}
/* --- End Video --- */


/*
** Input (Ported to evdev)
*/

/* --- Original osd_initinput --- */
// static void osd_initinput()
// {
// psxcontrollerInit();
// }

/* --- RV1103 Linux osd_initinput --- */
static void osd_initinput() {
  input_init(); // *** 替换 ***
}

/* --- Original osd_getinput --- */
// void osd_getinput(void)
// {
// const int ev[16]={...};
// static int oldb=0xffff;
// int b=psxReadInput();
// ... (Original psx controller logic) ...
// }

/* --- RV1103 Linux osd_getinput --- */
void osd_getinput(void) {
    // 保存上一次的 8 位键盘状态
    static uint8_t old_my_input = 0;

    // *** 读取当前的 8 位键盘状态 ***
    // Bit 0: A (Tab), Bit 1: B (1), Bit 2: Select (Space), Bit 3: Start (Enter)
    // Bit 4: Up (W), Bit 5: Down (S), Bit 6: Left (A), Bit 7: Right (D)
    uint8_t my_input = input_read_joypad();

    // 计算哪些按键状态发生了变化
    uint8_t chg = my_input ^ old_my_input;

    // 如果没有任何变化，直接返回
    if (chg == 0) {
        return;
    }

    // **** 添加日志：打印当前状态和变化 ****
    printf("DEBUG: my_input = 0x%02X, changed_bits = 0x%02X\n", my_input, chg);
    // **** 日志结束 ****

    // 定义一个查找表，将 my_input 的比特位索引映射到 Nofrendo 事件 ID
    const int nes_event_map[8] = {
        event_joypad1_a,      // my_input Bit 0 (Tab) -> NES A
        event_joypad1_b,      // my_input Bit 1 (1) -> NES B
        event_joypad1_select, // my_input Bit 2 (Space) -> NES Select
        event_joypad1_start,  // my_input Bit 3 (Enter) -> NES Start
        event_joypad1_up,     // my_input Bit 4 (W) -> NES Up
        event_joypad1_down,   // my_input Bit 5 (S) -> NES Down
        event_joypad1_left,   // my_input Bit 6 (A) -> NES Left
        event_joypad1_right   // my_input Bit 7 (D) -> NES Right
    };

    // 遍历变化的比特位
    for (int bit_index = 0; bit_index < 8; bit_index++) {
        // 检查第 bit_index 位是否发生了变化
        if ((chg >> bit_index) & 1) {
            // 获取对应的 Nofrendo 事件 ID
            int event_id = nes_event_map[bit_index];
            if (event_id == 0) continue; // 跳过未映射的位 (虽然这里都映射了)

            // 获取事件处理器函数指针
            event_t handler = event_get(event_id);

            printf("DEBUG: Bit %d changed. Event ID: %d. Handler found: %p\n",
                   bit_index, event_id, handler);

            if (handler) {
                // 检查当前 my_input 的第 bit_index 位是 1 (按下) 还是 0 (松开)
                bool pressed = (my_input >> bit_index) & 1;

                printf("DEBUG: Sending event for bit %d (Event ID: %d): %s\n",
                       bit_index, event_id, pressed ? "Pressed (MAKE)" : "Released (BREAK)");

                // 调用事件处理器，发送 MAKE 或 BREAK 状态
                handler(pressed ? INP_STATE_MAKE : INP_STATE_BREAK);
            }
        }
    }

    // 更新上一次的状态
    old_my_input = my_input;
}

static void osd_freeinput(void)
{
  input_cleanup();
}

void osd_getmouse(int *x, int *y, int *button)
{
}
/* --- End Input --- */


/*
** Shutdown
*/

/* this is at the bottom, to eliminate warnings */
void osd_shutdown()
{
  osd_stopsound(); // Calls stubbed function
  osd_freeinput(); // Calls stubbed function
  fb_cleanup();
}

static int logprint(const char *string)
{
 return printf("%s", string);
}

/*
** Startup (Ported to Linux)
*/

/* --- Original osd_init --- */
// int osd_init()
// {
//   log_chain_logfunc(logprint);
// 
//   if (osd_init_sound())
//     return -1;
// 
//   ili9341_init();
//   ili9341_write_frame(0,0,320,240,NULL);
//   vidQueue=xQueueCreate(1, sizeof(bitmap_t *));
//   xTaskCreatePinnedToCore(&videoTask, "videoTask", 2048, NULL, 5, NULL, 1);
//   osd_initinput();
//   return 0;
// }

/* --- RV1103 Linux osd_init --- */
int osd_init()
{
  log_chain_logfunc(logprint);
  printf("OSD Linux: Initializing...\n");

  if (osd_init_sound()) // 调用你的 STUBBED 版本
    return -1;

    /* --- 替换 ESP32 硬件初始化 --- */
  fb_init(); // *** 替换 *** 调用你的 Framebuffer 初始化
  fb_clear(); // 你可以加一个清屏函数

  /* --- 替换 FreeRTOS 任务创建 --- */
  // vidQueue=xQueueCreate(...) // (被 PTHREAD_MUTEX_INITIALIZER 替代)
  
  pthread_t video_thread;
  pthread_create(&video_thread, NULL, videoTask_linux, NULL); // *** 替换 ***
  
  osd_initinput(); // 调用你移植的 Linux input 版本
  
  printf("OSD Linux: Initialization complete.\n");
  return 0;
}
