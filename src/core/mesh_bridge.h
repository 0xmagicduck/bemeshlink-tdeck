// Device-only access to the MeshCore node for *_device.cpp files that need more than mesh_api.h.
#pragma once
#include "MyMesh.h"

class MeshApiBridge {
public:
  static MyMesh& mesh() { return the_mesh; }
  static NodePrefs& prefs() { return the_mesh._prefs; }
  static void save_prefs() { the_mesh.savePrefs(); }
  static void save_channels() { the_mesh.saveChannels(); }
  static void contacts_dirty() { the_mesh.contactsDirty(5000); }
  static void flush_contacts() {
    if (!the_mesh.dirty_contacts_expiry) return;
    the_mesh.saveContacts();
    the_mesh.dirty_contacts_expiry = 0;
  }
  static void delete_blob(const uint8_t* key, int len) { the_mesh._store->deleteBlobByKey(key, len); }
  static bool phone_connected() { return the_mesh._serial && the_mesh._serial->isConnected(); }
  static void expect_ack(uint32_t ack, ContactInfo* c) {
    auto& t = the_mesh.expected_ack_table[the_mesh.next_ack_idx];
    t.msg_sent = millis(); t.ack = ack; t.contact = c;
    the_mesh.next_ack_idx = (the_mesh.next_ack_idx + 1) % EXPECTED_ACK_TABLE_SIZE;
  }
  // Keep-alives for a room or repeater that asked for them at login.
  static void start_connection(const ContactInfo& c, uint16_t keep_alive_secs) { the_mesh.startConnection(c, keep_alive_secs); }
  static void send_flood_scoped(mesh::Packet* pkt) { the_mesh.sendFloodScoped(default_scope(), pkt, 0); }
  // Scope (region) used for the next flood sends; null key = default scope. See MyMesh::sendFloodScoped.
  static TransportKey& send_scope() { return the_mesh.send_scope; }
  static bool& send_unscoped() { return the_mesh.send_unscoped; }
  static TransportKey default_scope() {
    TransportKey k;
    memcpy(&k.key, the_mesh._prefs.default_scope_key, sizeof(k.key));
    return k;
  }
};

extern void (*mesh_reboot_tap)();   // the phone app or the text CLI asked for a reboot or power off
extern void (*mesh_rx_tap)(float snr, float rssi, const uint8_t raw[], int len);
extern const uint8_t* mesh_signed_author;   // set while a room post is delivered to the listener
extern bool (*mesh_response_tap)(const ContactInfo& contact, const uint8_t* data, uint8_t len);
