// What the Nodes app needs from MeshCore beyond mesh_api.h. Device: nodes_mesh_device.cpp
// (through core/mesh_bridge.h); simulator: nodes_mesh_sim.cpp.
#pragma once
#include <stdint.h>
#include "core/mesh_api.h"

namespace nodes_mesh {

void boot();   // once, after the mesh is up
void loop();   // every main-loop pass: timeouts (and simulated replies)

// Contacts as the list sees them (the simulator can add a crowd: BML_NODES_MANY=1).
int contact_count();
bool contact_at(int i, mesh_api::Contact& out);
bool contact_find(const uint8_t* key_prefix, int prefix_len, mesh_api::Contact& out);

enum TraceErr : uint8_t { TRACE_OK, TRACE_NO_CONTACT, TRACE_NO_PATH, TRACE_NOTHING, TRACE_TOO_LONG, TRACE_SEND_FAILED };
// Sends a trace along the contact's known path (and back). The reply arrives as an EV_RX_RAW frame,
// parsed with nodes::parse_trace(tag). timeout_ms: when to give up.
TraceErr trace(const uint8_t key[32], uint32_t& tag, uint32_t& timeout_ms);

// Status request to a repeater or room server (mesh_api::request_status on the device).
bool request_status(const uint8_t key[32], mesh_api::StatusFn fn, void* ctx);

// Login to a repeater or room server. fn(ok, admin, ctx); ok=false and timed_out=true on no reply.
typedef void (*LoginFn)(bool ok, bool admin, bool timed_out, void* ctx);
bool login(const uint8_t key[32], const char* password, LoginFn fn, void* ctx);
void login_cancel();

// CLI command to a repeater or room we are logged into as admin; the reply arrives as EV_CLI_REPLY.
bool send_cli(const uint8_t key[32], const char* command, uint32_t& timeout_ms);

// Re-broadcasts the contact's advert zero-hop so nearby nodes can add it.
bool share_zero_hop(const uint8_t key[32]);

}  // namespace nodes_mesh
