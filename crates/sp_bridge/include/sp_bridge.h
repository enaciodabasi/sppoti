#ifndef SP_BRIDGE_H
#define SP_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpBridgeHandle SpBridgeHandle;

typedef enum {
    SP_EVENT_SESSION_READY = 1,
    SP_EVENT_TRACK_READY = 2,
    SP_EVENT_TRACK_ENDED = 3,
    SP_EVENT_POSITION_UPDATE = 4,
    SP_EVENT_ERROR = 5,
    SP_EVENT_DISCONNECTED = 6
} SpEventType;

typedef void (*SpPcmCallback)(const float* interleaved_lr, size_t frame_count, void* userdata);
typedef void (*SpEventCallback)(SpEventType type, int32_t code, uint32_t pos_ms, const char* msg,
                                void* userdata);

SpBridgeHandle* sp_bridge_create(const char* cache_dir, SpPcmCallback pcm_cb,
                                 SpEventCallback evt_cb, void* userdata);
int32_t sp_bridge_connect_oauth(SpBridgeHandle* h, const char* access_token);
int32_t sp_bridge_connect_streaming(SpBridgeHandle* h);
int32_t sp_bridge_load_track(SpBridgeHandle* h, const char* track_uri, uint32_t start_pos_ms,
                             bool auto_play);
int32_t sp_bridge_pause(SpBridgeHandle* h);
int32_t sp_bridge_resume(SpBridgeHandle* h);
int32_t sp_bridge_seek(SpBridgeHandle* h, uint32_t pos_ms);
int32_t sp_bridge_stop(SpBridgeHandle* h);
void sp_bridge_destroy(SpBridgeHandle* h);

#ifdef __cplusplus
}
#endif

#endif
