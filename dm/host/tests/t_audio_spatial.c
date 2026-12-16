// Spatial audio on headphones (hle_audio.c, DM_AUDIO_SPATIAL): a stereo headphone route tells games 6 channels, and a six-channel output goes through an AUSpatialMixer
// connected in front of the output unit, its six int16 channels the mixer's six float inputs in MPEG 5.1 A order. Moving to the speakers drops the mixer for the
// host's stereo fold; DM_AUDIO_SPATIAL=0 keeps headphones stereo. Mock units and devices, no hardware needed.
#include <AudioToolbox/AudioToolbox.h>
#include <assert.h>
#include <pthread.h>
#include <sys/wait.h>
#include <time.h>

static AudioComponent mock_find(AudioComponent, const AudioComponentDescription *);
static OSStatus mock_new(AudioComponent, AudioComponentInstance *);
static OSStatus mock_get(AudioUnit, AudioUnitPropertyID, AudioUnitScope, AudioUnitElement, void *, UInt32 *);
static OSStatus mock_set(AudioUnit, AudioUnitPropertyID, AudioUnitScope, AudioUnitElement, const void *, UInt32);
static OSStatus mock_add(AudioUnit, AudioUnitPropertyID, AudioUnitPropertyListenerProc, void *);
static OSStatus mock_remove(AudioUnit, AudioUnitPropertyID, AudioUnitPropertyListenerProc, void *);
static OSStatus mock_init(AudioUnit);
static OSStatus mock_start(AudioUnit);
static OSStatus mock_stop(AudioUnit);
static OSStatus mock_uninit(AudioUnit);
static OSStatus mock_dispose(AudioComponentInstance);
#define AudioComponentFindNext mock_find
#define AudioComponentInstanceNew mock_new
#define AudioUnitGetProperty mock_get
#define AudioUnitSetProperty mock_set
#define AudioUnitAddPropertyListener mock_add
#define AudioUnitRemovePropertyListenerWithUserData mock_remove
#define AudioUnitInitialize mock_init
#define AudioOutputUnitStart mock_start
#define AudioOutputUnitStop mock_stop
#define AudioUnitUninitialize mock_uninit
#define AudioComponentInstanceDispose mock_dispose
static OSStatus mock_aogpd(AudioObjectID, const AudioObjectPropertyAddress *, UInt32, const void *, UInt32 *, void *);
static OSStatus mock_aogpds(AudioObjectID, const AudioObjectPropertyAddress *, UInt32, const void *, UInt32 *);
static OSStatus mock_oadd(AudioObjectID, const AudioObjectPropertyAddress *, AudioObjectPropertyListenerProc, void *);
static OSStatus mock_oremove(AudioObjectID, const AudioObjectPropertyAddress *, AudioObjectPropertyListenerProc, void *);
#define AudioObjectGetPropertyData mock_aogpd
#define AudioObjectGetPropertyDataSize mock_aogpds
#define AudioObjectAddPropertyListener mock_oadd
#define AudioObjectRemovePropertyListener mock_oremove
#include "../hle_audio.c"
__thread _Atomic int dm_host_work;

// Two kinds of unit: the output unit and the spatial mixer, each with what the host set on it
typedef struct {
    OSType sub; int live, inited;
    AudioStreamBasicDescription in_fmt, out_fmt; AudioChannelLayoutTag in_layout, out_layout;
    UInt32 out_type, source_mode, algorithm, head_tracking, elements;
    AURenderCallbackStruct cb; AudioUnitConnection conn; int connected;
} fake_t;
static fake_t units[8];
static int find_live(OSType sub) { int r = -1; for (int i = 0; i < 8; i++) if (units[i].live && units[i].sub == sub) { assert(r < 0); r = i; } return r; }
static AudioComponent mock_find(AudioComponent c, const AudioComponentDescription *d) {
    (void)c; assert(d->componentSubType == kAudioUnitSubType_DefaultOutput || d->componentSubType == kAudioUnitSubType_SpatialMixer);
    return (AudioComponent)(uintptr_t)d->componentSubType;
}
static OSStatus mock_new(AudioComponent c, AudioComponentInstance *au) {
    for (int i = 0; i < 8; i++) if (!units[i].live) { memset(&units[i], 0, sizeof units[i]); units[i].live = 1; units[i].sub = (OSType)(uintptr_t)c; *au = (AudioUnit)&units[i]; return noErr; }
    assert(!"too many units");
}
static fake_t *F(AudioUnit au) { fake_t *f = (fake_t *)au; assert(f >= units && f < units + 8 && f->live); return f; }
enum { DEV = 100 };
static UInt32 transport = kAudioDeviceTransportTypeBluetooth, data_source = 'ispk';
static OSStatus mock_get(AudioUnit au, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, void *data, UInt32 *size) {
    (void)F(au); (void)scope; (void)el;
    if (id == kAudioOutputUnitProperty_CurrentDevice) { AudioDeviceID d = DEV; memcpy(data, &d, sizeof d); return noErr; }
    if (id == kAudioUnitProperty_StreamFormat) { AudioStreamBasicDescription f = {.mSampleRate = 48000}; memcpy(data, &f, sizeof f); return noErr; }
    if (id == kAudioDevicePropertyBufferFrameSizeRange) { AudioValueRange r = {15, 4096}; memcpy(data, &r, sizeof r); return noErr; }
    if (id == kAudioDevicePropertyBufferFrameSize) { UInt32 n = 240; memcpy(data, &n, sizeof n); return noErr; }
    (void)size; return kAudioUnitErr_InvalidProperty;
}
static OSStatus mock_set(AudioUnit au, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, const void *data, UInt32 size) {
    fake_t *f = F(au); assert(el == 0);
    switch (id) {
    case kAudioUnitProperty_StreamFormat: assert(size == sizeof(AudioStreamBasicDescription)); if (scope == kAudioUnitScope_Input) memcpy(&f->in_fmt, data, size); else memcpy(&f->out_fmt, data, size); break;
    case kAudioUnitProperty_AudioChannelLayout: if (scope == kAudioUnitScope_Input) f->in_layout = ((const AudioChannelLayout *)data)->mChannelLayoutTag; else f->out_layout = ((const AudioChannelLayout *)data)->mChannelLayoutTag; break;
    case kAudioUnitProperty_SetRenderCallback: memcpy(&f->cb, data, sizeof f->cb); break;
    case kAudioUnitProperty_MakeConnection: memcpy(&f->conn, data, sizeof f->conn); f->connected = 1; break;
    case kAudioUnitProperty_SpatialMixerOutputType: f->out_type = *(const UInt32 *)data; break;
    case kAudioUnitProperty_SpatialMixerSourceMode: f->source_mode = *(const UInt32 *)data; break;
    case kAudioUnitProperty_SpatializationAlgorithm: f->algorithm = *(const UInt32 *)data; break;
    case kAudioUnitProperty_SpatialMixerEnableHeadTracking: f->head_tracking = *(const UInt32 *)data; break;
    case kAudioUnitProperty_ElementCount: f->elements = *(const UInt32 *)data; break;
    default: break;
    }
    return noErr;
}
static OSStatus mock_add(AudioUnit au, AudioUnitPropertyID id, AudioUnitPropertyListenerProc cb, void *ctx) { (void)F(au); (void)id; (void)cb; (void)ctx; return noErr; }
static OSStatus mock_remove(AudioUnit au, AudioUnitPropertyID id, AudioUnitPropertyListenerProc cb, void *ctx) { (void)F(au); (void)id; (void)cb; (void)ctx; return noErr; }
static OSStatus mock_init(AudioUnit au) { F(au)->inited = 1; return noErr; }
static OSStatus mock_start(AudioUnit au) { (void)F(au); return noErr; }
static OSStatus mock_stop(AudioUnit au) { (void)F(au); return noErr; }
static OSStatus mock_uninit(AudioUnit au) { F(au)->inited = 0; return noErr; }
static OSStatus mock_dispose(AudioComponentInstance au) { F(au)->live = 0; return noErr; }

static AudioObjectPropertyListenerProc device_listener[3];
static OSStatus mock_aogpd(AudioObjectID id, const AudioObjectPropertyAddress *pa, UInt32 q, const void *qd, UInt32 *sz, void *data) {
    (void)q; (void)qd; (void)sz;
    switch (pa->mSelector) {
    case kAudioHardwarePropertyDefaultOutputDevice: { AudioDeviceID d = DEV; memcpy(data, &d, sizeof d); return noErr; }
    case kAudioDevicePropertyStreamFormat: { assert(id == DEV); AudioStreamBasicDescription f = {.mChannelsPerFrame = 2}; memcpy(data, &f, sizeof f); return noErr; }
    case kAudioDevicePropertyTransportType: memcpy(data, &transport, sizeof transport); return noErr;
    case kAudioDevicePropertyDataSource: memcpy(data, &data_source, sizeof data_source); return noErr;
    default: return kAudioHardwareUnknownPropertyError;   // no name, no speaker layout: a stereo device
    }
}
static OSStatus mock_aogpds(AudioObjectID id, const AudioObjectPropertyAddress *pa, UInt32 q, const void *qd, UInt32 *sz) { (void)id; (void)pa; (void)q; (void)qd; (void)sz; return kAudioHardwareUnknownPropertyError; }
static OSStatus mock_oadd(AudioObjectID id, const AudioObjectPropertyAddress *pa, AudioObjectPropertyListenerProc cb, void *ctx) {
    (void)ctx;
    if (id == DEV) {
        int i = pa->mSelector == kAudioDevicePropertyStreamFormat ? 0 : pa->mSelector == kAudioDevicePropertyPreferredChannelLayout ? 1 : 2;
        if (i == 2) assert(pa->mSelector == kAudioDevicePropertyDataSource);
        device_listener[i] = cb;
    }
    return noErr;
}
static OSStatus mock_oremove(AudioObjectID id, const AudioObjectPropertyAddress *pa, AudioObjectPropertyListenerProc cb, void *ctx) { (void)id; (void)pa; (void)cb; (void)ctx; return noErr; }

uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec; }
static struct { const void *key; void *value; } object;
void *objmap_get(const void *key) { assert(key == object.key); return object.value; }
void objmap_put(const void *key, void *value) { assert(!object.key); object.key = key; object.value = value; }
void *objmap_del(const void *key) { assert(key == object.key); void *value = object.value; object.key = NULL; object.value = NULL; return value; }
void hle_signal_system_event(void *g) { (void)g; }
int hle_signal_bound_system_event(void *g) { (void)g; return 1; }
void hle_bind_system_event(void *g, int autoclear) { (void)g; (void)autoclear; }
void hle_destroy_system_event(void *g) { (void)g; }
module_t *module_of(const void *p) { (void)p; return NULL; }
int dm_guest_as_contains(uintptr_t a) { (void)a; return 0; }
void dm_host_helper_qos(qos_class_t q) { (void)q; }
void dm_audio_device_changed(void) {}

static int wait_for(aout *a, int dev_ch, int spatial) {
    uint64_t until = now_ns() + 2 * NSEC_PER_SEC;
    for (;;) {
        pthread_mutex_lock(&g_aos_lock); int ok = a->dev_ch == dev_ch && a->spatial == spatial; pthread_mutex_unlock(&g_aos_lock);
        if (ok) return 1;
        if (now_ns() > until) return 0;
        usleep(1000);
    }
}
static void route_event(int which) {
    static const AudioObjectPropertySelector sel[] = {kAudioDevicePropertyStreamFormat, kAudioDevicePropertyPreferredChannelLayout, kAudioDevicePropertyDataSource};
    AudioObjectPropertyAddress pa = {sel[which], kAudioObjectPropertyScopeOutput, kAudioObjectPropertyElementMain};
    assert(device_listener[which]); device_listener[which](DEV, 1, &pa, NULL);
}

int main(void) {
    // DM_AUDIO_SPATIAL=0: AirPods stay a stereo route (a child, since the setting is read once)
    pid_t pid = fork();
    if (!pid) { setenv("DM_AUDIO", "1", 1); setenv("DM_AUDIO_SPATIAL", "0", 1); _exit(dm_audio_route() == 2 ? 0 : 1); }
    int status; waitpid(pid, &status, 0); assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    setenv("DM_AUDIO", "1", 1); unsetenv("DM_AUDIO_SPATIAL");   // the default with real output: on
    // Bluetooth headphones (AirPods): games are told six channels
    assert(dm_audio_route() == 6 && atomic_load(&g_route_spatial) == 1 && device_listener[2]);

    void *key = dm_pcmout_open_sink(); aout *a = ao(key);
    assert(a->sink_pcm && a->dev_ch == 6 && a->spatial && a->mix && a->sp_pcm);
    int o = find_live(kAudioUnitSubType_DefaultOutput), m = find_live(kAudioUnitSubType_SpatialMixer);
    assert(o >= 0 && m >= 0 && units[o].inited && units[m].inited);
    // The mixer: six float inputs in MPEG 5.1 A, an ambience bed, rendered for headphones with head tracking; stereo float out, connected to the output unit
    assert(units[m].in_fmt.mChannelsPerFrame == 6 && (units[m].in_fmt.mFormatFlags & kAudioFormatFlagIsFloat) && (units[m].in_fmt.mFormatFlags & kAudioFormatFlagIsNonInterleaved));
    assert(units[m].in_layout == kAudioChannelLayoutTag_MPEG_5_1_A && units[m].out_layout == kAudioChannelLayoutTag_Stereo && units[m].out_fmt.mChannelsPerFrame == 2);
    assert(units[m].out_type == kSpatialMixerOutputType_Headphones && units[m].source_mode == kSpatialMixerSourceMode_AmbienceBed);
    assert(units[m].algorithm == kSpatializationAlgorithm_UseOutputType && units[m].head_tracking == 1 && units[m].elements == 1);
    assert(units[m].cb.inputProc == sp_render && units[m].cb.inputProcRefCon == a);
    assert(units[o].connected && units[o].conn.sourceAudioUnit == a->mix && units[o].in_fmt.mChannelsPerFrame == 2 && !units[o].cb.inputProc);

    // The mixer's input callback: the sink's six channels, each its own float buffer
    int16_t pcm[64 * DM_AUDIO_SINK_CHANNELS];
    for (int i = 0; i < 64; i++) for (int j = 0; j < DM_AUDIO_SINK_CHANNELS; j++) pcm[i * DM_AUDIO_SINK_CHANNELS + j] = (int16_t)(1000 * (j + 1) + i);
    aout_buf b = {.ptr = pcm, .cap = sizeof pcm, .size = sizeof pcm}; assert(dm_pcmout_append(key, &b));
    float ch[6][48];
    struct { UInt32 n; AudioBuffer b[6]; } list = {6, {{0}}};
    for (int c = 0; c < 6; c++) list.b[c] = (AudioBuffer){1, sizeof ch[c], ch[c]};
    atomic_store(&a->state, STATE_STARTED);
    AudioUnitRenderActionFlags fl = 0;
    assert(sp_render(a, &fl, NULL, 0, 48, (AudioBufferList *)&list) == noErr);
    atomic_store(&a->state, STATE_STOPPED);
    for (int i = 0; i < 48; i++) for (int c = 0; c < 6; c++) assert(ch[c][i] == (float)(1000 * (c + 1) + i) / 32768.f);
    assert(atomic_load(&a->cb_n) == 1);

    // Moved to the built-in speakers: a stereo route, the mixer goes and the host folds the six to two
    transport = kAudioDeviceTransportTypeBuiltIn; data_source = 'ispk';
    route_event(2);
    assert(wait_for(a, 2, 0) && dm_audio_route() == 2 && !a->mix);
    assert(find_live(kAudioUnitSubType_SpatialMixer) < 0);
    o = find_live(kAudioUnitSubType_DefaultOutput);
    assert(units[o].in_fmt.mChannelsPerFrame == 2 && units[o].cb.inputProc == au_render && !units[o].connected);
    // Headphones into the jack (the data source becomes 'hdpn'): spatial again
    data_source = 'hdpn';
    route_event(2);
    assert(wait_for(a, 6, 1) && dm_audio_route() == 6 && find_live(kAudioUnitSubType_SpatialMixer) >= 0);

    dm_pcmout_close(key);
    assert(!object.key && find_live(kAudioUnitSubType_SpatialMixer) < 0 && find_live(kAudioUnitSubType_DefaultOutput) < 0);
    puts("t_audio_spatial: ok");
    return 0;
}
