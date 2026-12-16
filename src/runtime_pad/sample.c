// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* runtime_pad.c part: one pad sample: the host devices, BB_PAD_FILE injection, recording and replay.
 * #included by runtime_pad.c in order (one translation unit: it shares that file's
 * statics); not compiled on its own. */

/* A Steam Deck's or Steam Controller's own controls as the gamepad: in desktop mode Steam's
 * desktop layout also turns them into keys and the mouse (buttons into keys and clicks, the right
 * trackpad and stick into the mouse) while SDL reads them as the gamepad, and the game took each
 * press twice (the keyboard's prompts, the mouse turning the camera: the right stick also moves
 * Steam's mouse, and the camera jumped with it, 2026-10-23). The gamepad is then the gamepad: no
 * keys and no mouse at all. BB_DECK_DESKTOP_INPUT=1 keeps the keyboard and mouse. */
/* For the window (gpu/shim/window.cpp): its keyboard and mouse events are dropped as well. */
#include "../../gpu/shim/bb_env.h"
#include "../runtime_atlas_release.h"
int runtime_pad_steam_only(void) { return atomic_load_explicit(&steam_only_now,memory_order_relaxed); }

/* bbport (Linux fork): BB_KEYBOARD=0 (local co-op): this game ignores the keyboard and the
 * mouse, which reach whichever game window has the focus; its player has a gamepad. */
static int keyboard_enabled(void) {
    static int enabled=-1;
    if (enabled<0) { const char *v=bb_env("BB_KEYBOARD"); enabled=!(v && v[0]=='0'); }
    return enabled;
}

static int steam_pad_only(SDL_Gamepad *g) {
    static int off=-1;
    if (off<0) { const char *e=bb_env("BB_DECK_DESKTOP_INPUT"); off=e && e[0]=='1'; }
    if (off || !g) return 0;
    const char *name=SDL_GetGamepadName(g);
    const int steam=name && (strstr(name,"Steam Deck") || strstr(name,"Steam Controller"));
    static int told;
    if (steam && !told) {
        told=1;
        printf("Runtime: %s as the gamepad: keyboard and mouse ignored (Steam's desktop layout; "
               "BB_DECK_DESKTOP_INPUT=1 keeps them)\n",name);
    }
    return steam;
}

/* Issue #7 of the Linux fork: the camera turned two or three times faster on a diagonal, with any
 * controller (and in shadPS4). Measured 2026-10-15 (camera yaw/pitch read while the stick was held
 * at set positions): the camera turns in proportion to how far the stick is pushed, diagonals
 * included, up to ~82 degrees a second; past ~96% of the stick's reach the game switches to its
 * fast turn, 174 degrees a second sideways, and does so whenever the stick is not near vertical
 * (still at 60 degrees from horizontal, not at 80) - so a stick pushed all the way on a diagonal
 * turned sideways at full speed. With pad_camera_diagonal=1 a camera stick that far out between 20
 * and 80 degrees from horizontal is pulled in to 93%: the diagonal turns at the proportional
 * speed, the fast turn stays straight sideways. Off by default: it is how the game turns on a PS4
 * too, and without the fast turn on diagonals the camera feels heavier to players used to it. */
static void camera_diagonal(PadData *d) {
    if (!pad_camera_diagonal) return;
    const float dx=(float)d->right_x-128.0f, dy=(float)d->right_y-128.0f;
    const float reach=sqrtf(dx*dx+dy*dy)/127.0f;
    const float ax=fabsf(dx), ay=fabsf(dy);
    if (reach<0.94f || ay<=ax*0.364f || ay>=ax*5.67f) return; /* tan 20 and tan 80 degrees */
    const float scale=0.93f/reach;
    d->right_x=(uint8_t)lrintf(128.0f+dx*scale);
    d->right_y=(uint8_t)lrintf(128.0f+dy*scale);
}
/* The controller's sticks swapped and the camera stick inverted, as bbport.ini asks; keyboard and
 * mouse are applied later and keep their own directions (mouse_invert_x / mouse_invert_y). */
static void apply_stick_options(PadData *d) {
    if (pad_swap_sticks) {
        uint8_t t=d->left_x; d->left_x=d->right_x; d->right_x=t;
        t=d->left_y; d->left_y=d->right_y; d->right_y=t;
    }
    if (pad_invert_look_x) d->right_x=(uint8_t)(256-d->right_x>255 ? 255 : 256-d->right_x);
    if (pad_invert_look_y) d->right_y=(uint8_t)(256-d->right_y>255 ? 255 : 256-d->right_y);
}
/* Hunter's Atlas (BB_ATLAS_ENABLED=1): its map and quick-menu tile read the pad; off, nothing of
 * the input path below changes. */
static int atlas_on(void) {
    static int on=-1;
    if (on<0) { const char *v=bb_env("BB_ATLAS_ENABLED"); on=v && v[0] && strcmp(v,"0"); }
    return on;
}
static void sample_host(PadData *d) {
    report_guest_heap();
    memset(d,0,sizeof(*d));
    d->left_x=d->left_y=d->right_x=d->right_y=128;
    d->orientation[3]=1.0f;
    d->acceleration[1]=1.0f; /* 1 g up: the controller lying flat (zeros read as free fall) */
    d->connected=1; d->connected_count=connected_count ? connected_count : 1;
    d->timestamp=now_us();
    const float motion_dt=motion.last_us && d->timestamp>motion.last_us
                              ? (float)(d->timestamp-motion.last_us)*1e-6f : 0.0f;
    motion.last_us=d->timestamp;
    motion.shaking=0;
    SDL_Gamepad *g=current_gamepad();
    if (!bindings_ready) {
        load_bindings(); bindings_ready=1; bbgpu_mouse_look_enable(mouse_look && keyboard_enabled());
    }
    /* The mouse's motion and wheel since the last sample (always taken: none of it piles up while
     * the menu is open); it counts while the window holds the mouse. */
    double mouse_dx=0, mouse_dy=0;
    int wheel_up=0, wheel_down=0;
    bbgpu_mouse_take(&mouse_dx,&mouse_dy,&wheel_up,&wheel_down);
    const int captured=bbgpu_mouse_captured();
    /* Menu open: neutral input. With Hunter's Atlas the input is read anyway (its map is driven by
     * it) and sample_atlas() gives the game the neutral input. */
    if (bbgpu_overlay_captures_input() && !atlas_on()) { apply_mouse_look(d,0,0,d->timestamp,0); return; }
    const bool *k=SDL_WasInit(SDL_INIT_VIDEO) ? SDL_GetKeyboardState(NULL) : NULL;
    /* In a game's pointer menu (the mouse released) the buttons count too, but the left one, which
     * is the pointer's click (gpu/games/bloodborne_menu_pointer.cpp): the right one is L2 there as
     * the game's prompts show it (the storage box's pages, #44). */
    const int pointer_menu=!captured && bbgpu_pointer_wanted();
    mouse_buttons=(captured || pointer_menu) && SDL_WasInit(SDL_INIT_VIDEO) ? SDL_GetMouseState(NULL,NULL) : 0;
    if (!captured) mouse_buttons&=~SDL_BUTTON_LMASK;
    const int pad_only=steam_pad_only(g) || !keyboard_enabled();
    atomic_store_explicit(&steam_only_now,pad_only,memory_order_relaxed);
    if (pad_only) {
        k=NULL; mouse_buttons=0; wheel_up=wheel_down=0; mouse_dx=mouse_dy=0;
        memset((void *)key_latch,0,sizeof(key_latch)); /* taps latched before it counted */
    }
    mouse_wheel_step(d->timestamp,captured ? wheel_up : 0,captured ? wheel_down : 0);
    if (g) {
        int touch_right=0;
        back_combo=back_combo_wanted(g);
        back_held=back_combo && SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_BACK);
        for (int i=IN_CROSS;i<=IN_RIGHT;++i) {
            const int v=pad_value(g,i);
            if (i==IN_L2) d->l2=(uint8_t)v;
            if (i==IN_R2) d->r2=(uint8_t)v;
            if (i==IN_TOUCHPAD_RIGHT) touch_right=v>30;
            else if (v>30) d->buttons|=input_buttons[i];
        }
        static const SDL_GamepadAxis stick_axes[4]={SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,
                                                    SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY};
        int16_t raw[4];
        for (int i=0;i<4;++i) raw[i]=(int16_t)SDL_GetGamepadAxis(g,stick_axes[i]);
        cal_load();
        cal_sample(raw);
        uint8_t *axis_out[4]={&d->left_x,&d->left_y,&d->right_x,&d->right_y};
        if (pad_deadzone_radial) {
            stick_deadzone(stick_travel(0,raw[0]),stick_travel(1,raw[1]),&d->left_x,&d->left_y);
            stick_deadzone(stick_travel(2,raw[2]),stick_travel(3,raw[3]),&d->right_x,&d->right_y);
        } else {
            for (int i=0;i<4;++i)
                *axis_out[i]=stick_axis(i,raw[i]); /* center 0 until the neutral is known */
        }
        if (pad_round_gate) {
            round_gate(0,&d->left_x,&d->left_y);
            round_gate(1,&d->right_x,&d->right_y);
        }
        apply_stick_options(d);
        if (SDL_GetNumGamepadTouchpads(g)>0) {
            const int fingers=SDL_GetNumGamepadTouchpadFingers(g,0);
            for (int finger=0;finger<fingers && d->touch_count<2;++finger) {
                bool down=false;
                float x=0, y=0;
                if (SDL_GetGamepadTouchpadFinger(g,0,finger,&down,&x,&y,NULL) && down) {
                    d->touches[d->touch_count++]=(PadTouch){.x=touch_axis(x,1919),
                        .y=touch_axis(y,942),.id=(uint8_t)finger};
                }
            }
        }
#ifdef __linux__
        else {
            const SDL_GamepadType type=SDL_GetGamepadType(g);
            if (type==SDL_GAMEPAD_TYPE_PS4 || type==SDL_GAMEPAD_TYPE_PS5) evdev_touchpad(d,d->timestamp);
        }
#endif
        if (motion_on()) motion_from_pad(d,g,motion_dt);
        // Back/Select on pads without a touch surface is a left-side click.
        if ((d->buttons & BTN_TOUCHPAD) && !d->touch_count) touch_click(d,0);
        if (touch_right) touch_click(d,1);
        if (back_combo) {
            const int side=back_combo_side(g,d->timestamp);
            if (side>=0 && !d->touch_count) touch_click(d,side);
        }
    }
    {
        /* BB_PAD_TRACE=1 (diagnostics): the gamepad's buttons and touches as read, on change. */
        static int trace=-1; static uint32_t last_buttons=~0u; static int last_touches=-1;
        if (trace<0) { const char *e=bb_env("BB_PAD_TRACE"); trace=e && e[0]=='1'; }
        if (trace && g && (d->buttons!=last_buttons || d->touch_count!=last_touches)) {
            last_buttons=d->buttons; last_touches=d->touch_count;
            static int mapped; if (!mapped) { mapped=1; char *m=SDL_GetGamepadMapping(g); printf("Pad trace: mapping %s; joystick buttons %d\n",m ? m : "(none)",SDL_GetNumJoystickButtons(SDL_GetGamepadJoystick(g))); SDL_free(m); }
            printf("Pad trace: buttons 0x%x touches %d back %d\n",d->buttons,d->touch_count,
                   (int)SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_BACK));
        }
    }
    const int pad_active=g && (d->buttons || d->l2>30 || d->r2>30 || d->touch_count ||
                               stick_moved(d->left_x) || stick_moved(d->left_y) ||
                               stick_moved(d->right_x) || stick_moved(d->right_y));
    /* The Steam controller's trackpad mouse is the gamepad's: its prompts stay. */
    int keyboard_active=!pad_only &&
                        ((captured && (mouse_dx*mouse_dx+mouse_dy*mouse_dy>9.0 || wheel_up || wheel_down)) ||
                         (mouse_buttons!=0));
    for (int i=0;i<IN_COUNT && !keyboard_active;++i) keyboard_active=key_down(k,i);
    prompt_note(g,pad_active,keyboard_active);
    if (keyboard_active) gamepad_playing=0;
    else if (pad_active) gamepad_playing=1;
    apply_keyboard(d,k); /* the bound mouse buttons too */
    video_skip(d,k);
    if (motion_on()) {
        motion_from_desktop(d,k,&mouse_dx,&mouse_dy,captured);
        motion_report(d,motion_dt);
    }
    apply_mouse_look(d,mouse_dx,mouse_dy,d->timestamp,captured);
}

/* BB_PAD_FILE=<file>: scripted input for automated runs. The file holds whitespace-separated
 * tokens, re-read when it changes: button names (cross circle square triangle l1 r1 l2 r2 l3 r3
 * options touchpad touchpad_left touchpad_right up down left right) are held while listed;
 * touchpad defaults to a left-side click; lx= ly= rx= ry= (0..255) override
 * the sticks; mdx= mdy= move the mouse that many pixels at every pad read, as if the window held
 * it (mouse look tests). An empty file releases everything. */
static struct { uint32_t buttons; int stick[4]; int touch_side; float mouse[2]; } injected={0,{-1,-1,-1,-1},-1,{0,0}};
static int replay_armed;      /* 1 while a BB_PAD_REPLAY recording plays, 2 once it ended */
static int replay_running;    /* 0: (re)start at the next sample */
static uint64_t replay_start;
static void read_inject(void) {
    static const char *path; static int checked; static uint64_t last_check; static struct timespec mtime;
    if (!checked) { path=bb_env("BB_PAD_FILE"); checked=1; }
    if (!path || !*path) return;
    uint64_t now=now_us();
    if (now-last_check<20000) return;
    last_check=now;
    struct stat st;
    if (stat(path,&st)!=0) return;
    if (st.st_mtim.tv_sec==mtime.tv_sec && st.st_mtim.tv_nsec==mtime.tv_nsec) return;
    mtime=st.st_mtim;
    FILE *f=fopen(path,"r");
    if (!f) return;
    static const struct { const char *name; uint32_t ps; } names[]={
        {"cross",BTN_CROSS}, {"circle",BTN_CIRCLE}, {"square",BTN_SQUARE}, {"triangle",BTN_TRIANGLE},
        {"l1",BTN_L1}, {"r1",BTN_R1}, {"l2",BTN_L2}, {"r2",BTN_R2}, {"l3",BTN_L3}, {"r3",BTN_R3},
        {"options",BTN_OPTIONS}, {"touchpad",BTN_TOUCHPAD},
        {"up",BTN_UP}, {"down",BTN_DOWN}, {"left",BTN_LEFT}, {"right",BTN_RIGHT},
    };
    static const char *sticks[]={"lx=","ly=","rx=","ry="};
    injected.buttons=0;
    injected.touch_side=-1;
    for (int i=0;i<4;++i) injected.stick[i]=-1;
    injected.mouse[0]=injected.mouse[1]=0;
    int vpad_down[SDL_GAMEPAD_BUTTON_COUNT]={0};
    char token[64];
    while (fscanf(f,"%63s",token)==1) {
        if (!strncmp(token,"vpad:",5)) {
            const SDL_GamepadButton b=SDL_GetGamepadButtonFromString(token+5);
            if (b!=SDL_GAMEPAD_BUTTON_INVALID) vpad_down[b]=1;
        }
        if (!strcmp(token,"replay") && replay_armed!=1) { replay_armed=1; replay_running=0; } /* BB_PAD_REPLAY */
        if (!strcmp(token,"touchpad_left") || !strcmp(token,"touchpad_right")) {
            injected.buttons|=BTN_TOUCHPAD;
            injected.touch_side=!strcmp(token,"touchpad_right");
        }
        for (size_t i=0;i<sizeof(names)/sizeof(*names);++i) if (!strcmp(token,names[i].name)) injected.buttons|=names[i].ps;
        for (int i=0;i<4;++i) if (!strncmp(token,sticks[i],3)) { int v=atoi(token+3); injected.stick[i]=v<0 ? 0 : v>255 ? 255 : v; }
        if (!strncmp(token,"mdx=",4)) injected.mouse[0]=(float)atof(token+4);
        if (!strncmp(token,"mdy=",4)) injected.mouse[1]=(float)atof(token+4);
    }
    if (test_vpad) {
        for (int b=0;b<SDL_GAMEPAD_BUTTON_MISC1;++b)
            if (!SDL_SetJoystickVirtualButton(test_vpad,b,vpad_down[b]) && vpad_down[b])
                printf("Runtime: test gamepad button %d: %s\n",b,SDL_GetError());
    }
    fclose(f);
    printf("Runtime: pad file: buttons 0x%x sticks %d %d %d %d\n",injected.buttons,
           injected.stick[0],injected.stick[1],injected.stick[2],injected.stick[3]);
}
/* BB_PAD_RECORD=<file>: F9 starts and stops recording the pad state (gamepad or keyboard) with
 * the time since F9; BB_PAD_REPLAY=<file> plays such a recording back, started by the token
 * "replay" in BB_PAD_FILE (scripted tests repeat a route the player ran once). Lines: ms buttons
 * lx ly rx ry l2 r2, written when the state changes. */
typedef struct { uint32_t ms, buttons; uint8_t axes[4], l2, r2; } PadSample;
/* The clock of recordings and replays: time while the game shows its world (bbgpu_world_active),
 * counted per frame in the GPU layer, so a loading screen of another length (a lamp travel) does
 * not shift the inputs after it. BB_PAD_CLOCK=wall: the wall clock, as before. */
static uint64_t pad_clock_us(void) {
    static int wall=-1;
    if (wall<0) { const char *e=bb_env("BB_PAD_CLOCK"); wall=e && !strcmp(e,"wall"); }
    if (wall) return now_us();
    return bbgpu_world_us(); /* each world frame's whole interval (Display::Flip) */
}
static FILE *record_file;
static uint64_t record_start;
static PadSample record_last;
static void record_sample(const PadData *d) {
    static const char *path; static int checked, f9_was_down;
    if (!checked) { path=bb_env("BB_PAD_RECORD"); checked=1; }
    if (!path || !*path || !sdl_ready) return;
    const bool *k=SDL_GetKeyboardState(NULL);
    const int f9=k && k[SDL_SCANCODE_F9];
    if (f9 && !f9_was_down) {
        if (record_file) {
            fclose(record_file); record_file=NULL;
            printf("Runtime: pad recording stopped (%s)\n",path);
        } else if ((record_file=fopen(path,"w"))) {
            record_start=pad_clock_us();
            memset(&record_last,0xff,sizeof(record_last));
            printf("Runtime: pad recording started (%s, F9 stops)\n",path);
        }
    }
    f9_was_down=f9;
    if (!record_file) return;
    PadSample s={(uint32_t)((pad_clock_us()-record_start)/1000),d->buttons,
                 {d->left_x,d->left_y,d->right_x,d->right_y},d->l2,d->r2};
    if (s.buttons==record_last.buttons && !memcmp(s.axes,record_last.axes,4) &&
        s.l2==record_last.l2 && s.r2==record_last.r2) return;
    record_last=s;
    fprintf(record_file,"%u %u %u %u %u %u %u %u\n",s.ms,s.buttons,s.axes[0],s.axes[1],s.axes[2],
            s.axes[3],s.l2,s.r2);
    fflush(record_file);
}
static PadSample *replay; static size_t replay_count, replay_next;
static void replay_sample(PadData *d) {
    if (!replay_armed) return;
    if (!replay_running) {
        static int loaded;
        if (!loaded) {
            loaded=1;
            const char *path=bb_env("BB_PAD_REPLAY");
            FILE *f=path ? fopen(path,"r") : NULL;
            PadSample s; unsigned v[8]; size_t cap=0;
            while (f && fscanf(f,"%u %u %u %u %u %u %u %u",&v[0],&v[1],&v[2],&v[3],&v[4],&v[5],&v[6],&v[7])==8) {
                s=(PadSample){v[0],v[1],{(uint8_t)v[2],(uint8_t)v[3],(uint8_t)v[4],(uint8_t)v[5]},(uint8_t)v[6],(uint8_t)v[7]};
                if (replay_count==cap && !(replay=realloc(replay,(cap=cap ? cap*2 : 1024)*sizeof(*replay)))) break;
                replay[replay_count++]=s;
            }
            if (f) fclose(f);
            /* From the first input that is not neutral: the recording started (F9) a moment the replay
             * cannot know, while the player stood. */
            size_t lead=0;
            while (lead<replay_count && !replay[lead].buttons && replay[lead].l2<8 && replay[lead].r2<8 &&
                   abs(replay[lead].axes[0]-128)<24 && abs(replay[lead].axes[1]-128)<24 &&
                   abs(replay[lead].axes[2]-128)<24 && abs(replay[lead].axes[3]-128)<24) ++lead;
            if (lead<replay_count) {
                const uint32_t t0=replay[lead].ms;
                for (size_t i=lead;i<replay_count;++i) replay[i-lead]=replay[i], replay[i-lead].ms-=t0;
                replay_count-=lead;
            }
            printf("Runtime: pad replay of %zu samples from %s\n",replay_count,path ? path : "(unset)");
        }
        replay_start=pad_clock_us();
        replay_running=1;
        replay_next=0;
    }
    const uint32_t ms=(uint32_t)((pad_clock_us()-replay_start)/1000);
    while (replay_next<replay_count && replay[replay_next].ms<=ms) ++replay_next;
    if (!replay_next) return;
    if (replay_next==replay_count && ms>replay[replay_count-1].ms+500) {
        if (replay_armed==1) { puts("Runtime: pad replay finished"); replay_armed=2; }
        return;
    }
    const PadSample *s=&replay[replay_next-1];
    d->buttons=s->buttons;
    d->left_x=s->axes[0]; d->left_y=s->axes[1]; d->right_x=s->axes[2]; d->right_y=s->axes[3];
    d->l2=s->l2; d->r2=s->r2;
}
/* Touches as the DualShock 4 reports them: every finger that goes down gets a new id (1..127, kept
 * while it stays down) and the time since the first one went down. With id 0 and no hold time
 * the game ignored touchpad presses: no gesture menu from the touchpad, Back or Tab. */
static void touch_ids(PadData *d) {
    static uint8_t next_id=1, ids[2]; static int down[2]; static uint64_t since;
    for (int i=0;i<2;++i) {
        const int now=i<d->touch_count;
        if (now && !down[i]) { ids[i]=next_id; next_id=next_id==127 ? 1 : next_id+1; }
        down[i]=now;
        if (now) d->touches[i].id=ids[i];
    }
    if (!d->touch_count) since=0;
    else if (!since) since=d->timestamp;
    d->touch_held_time=d->touch_count ? (uint32_t)(d->timestamp-since) : 0;
}
/* After the menu or the text dialog closes, buttons still held (the Cross that accepted a
 * name, the button that closed the menu) stay hidden until released: the game would take them
 * as a new press. Each is shown again once let go, and a button pressed after the menu closed
 * shows at once (0xCydral's port; before, every button waited until all were released). From
 * Supermedo/bloodborne_pc 1d34202 (hold_after_capture), via Awaken's BloodBorneButPc and the
 * Linux fork. */
static uint32_t hold_after_capture;
/* Hunter's Atlas's input routing (MikeTat1988): the tile and the map take what they use from
 * the pad (bbgpu_atlas_route_pad); while the overlay or the map holds the input, the game gets
 * neutral input, and what is still held when they let it go stays hidden until released
 * (runtime_atlas_release.h, the same as hold_after_capture for the menu). bbport (Linux fork): the
 * pad as sample() below reads it (scripted input, the tap test, the injected mouse, the game
 * modules' filter), with the routing between the read and the game. */
/* Yharnam Together's co-op (bbgpu_coop_pad; nothing without it): party death, its free camera and
 * the party's cutscene vote change the pad the game reads; `captured`: the overlay holds it. */
static void coop_pad(PadData *d, int captured) {
    uint8_t sticks[4]={d->left_x,d->left_y,d->right_x,d->right_y};
    bbgpu_coop_pad(captured,&d->buttons,sticks,&d->l2,&d->r2);
    if (!captured) { d->left_x=sticks[0]; d->left_y=sticks[1]; d->right_x=sticks[2]; d->right_y=sticks[3]; }
}
static BbAtlasRelease atlas_release;
static void sample_atlas(PadData *d) {
    sample_host(d);
    record_sample(d);
    read_inject();
    replay_sample(d);
    d->buttons|=injected.buttons;
    if (injected.touch_side>=0) touch_click(d,injected.touch_side);
    else if ((d->buttons & BTN_TOUCHPAD) && !d->touch_count) touch_click(d,0);
    if (injected.buttons & BTN_L2) d->l2=255;
    if (injected.buttons & BTN_R2) d->r2=255;
    uint8_t *axes[4]={&d->left_x,&d->left_y,&d->right_x,&d->right_y};
    for (int i=0;i<4;++i) if (injected.stick[i]>=0) *axes[i]=(uint8_t)injected.stick[i];
    const uint32_t raw_buttons=d->buttons;
    uint8_t sampled_axes[4]={d->left_x,d->left_y,d->right_x,d->right_y},sampled_triggers[2]={d->l2,d->r2};
    const int capture_before=bbgpu_overlay_captures_input();
    d->buttons=bbgpu_atlas_route_pad(d->buttons,d->left_x,d->left_y,d->right_x,d->right_y);
    if (capture_before || bbgpu_overlay_captures_input()) {
        bb_atlas_remember(&atlas_release,raw_buttons,sampled_axes,sampled_triggers);
        d->buttons=0; d->left_x=d->left_y=d->right_x=d->right_y=128; d->l2=d->r2=0; d->touch_count=0;
        coop_pad(d,1);
        return;
    }
    bb_atlas_release_filter(&atlas_release,raw_buttons,&d->buttons,sampled_axes,sampled_triggers);
    d->left_x=sampled_axes[0]; d->left_y=sampled_axes[1]; d->right_x=sampled_axes[2]; d->right_y=sampled_axes[3];
    d->l2=sampled_triggers[0]; d->r2=sampled_triggers[1];
    if (injected.mouse[0]!=0 || injected.mouse[1]!=0)
        apply_mouse_look(d,injected.mouse[0],injected.mouse[1],d->timestamp,1);
    coop_pad(d,0);
    /* Game modules (a menu pointer's presses). */
    const uint8_t sticks[4]={d->left_x,d->left_y,d->right_x,d->right_y};
    bbgpu_filter_pad(&d->buttons,sticks);
    camera_diagonal(d);
    touch_ids(d);
}
static void sample(PadData *d) {
    if (atlas_on()) { sample_atlas(d); return; }
    sample_host(d);
    if (bbgpu_overlay_captures_input()) { hold_after_capture=UINT32_MAX; coop_pad(d,1); return; }
    record_sample(d);
    read_inject();
    replay_sample(d);
    d->buttons|=injected.buttons;
    hold_after_capture&=d->buttons;
    d->buttons&=~hold_after_capture;
    if (hold_after_capture & BTN_L2) d->l2=0;
    if (hold_after_capture & BTN_R2) d->r2=0;
    if (injected.touch_side>=0) touch_click(d,injected.touch_side);
    else if ((d->buttons & BTN_TOUCHPAD) && !d->touch_count) touch_click(d,0);
    if (injected.buttons & BTN_L2) d->l2=255;
    if (injected.buttons & BTN_R2) d->r2=255;
    uint8_t *axes[4]={&d->left_x,&d->left_y,&d->right_x,&d->right_y};
    for (int i=0;i<4;++i) if (injected.stick[i]>=0) *axes[i]=(uint8_t)injected.stick[i];
    /* BB_PAD_TAP_TEST=ms (diagnostics, #325): the right stick fully right for exactly that long
     * every 1.2 s, by the read's own clock, 20 s after the first read. */
    static int tap_ms=-1; static uint64_t tap_start;
    if (tap_ms<0) { const char *v=bb_env("BB_PAD_TAP_TEST"); tap_ms=v && *v ? atoi(v) : 0; tap_start=d->timestamp+20000000; }
    if (tap_ms>0 && d->timestamp>=tap_start && (d->timestamp-tap_start)%1200000<(uint64_t)tap_ms*1000) d->right_x=255;
    if (injected.mouse[0]!=0 || injected.mouse[1]!=0)
        apply_mouse_look(d,injected.mouse[0],injected.mouse[1],d->timestamp,1);
    coop_pad(d,0);
    /* Game modules (a menu pointer's presses). */
    const uint8_t sticks[4]={d->left_x,d->left_y,d->right_x,d->right_y};
    bbgpu_filter_pad(&d->buttons,sticks);
    camera_diagonal(d);
    touch_ids(d);
}
