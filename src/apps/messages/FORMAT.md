# Message text conventions

MeshCore carries plain text only: a direct message is one `TXT_MSG` payload, a channel message is
`"<sender name>: <body>"` in a `GRP_TXT` payload. Replies and reactions are conventions inside that
text, defined by the phone apps. This firmware reads and writes them so a T-Deck and a phone running
MeshCore One or MeshCore Open see the same conversation. Codec: `msg_codec.{h,cpp}`, tests:
`tests/test_messages_codec.cpp`.

## Limits (MeshCore companion-v1.19.0)

- `MAX_TEXT_LEN = 10 * CIPHER_BLOCK_SIZE = 160` bytes (`helpers/BaseChatMesh.h`).
- Direct text: up to 160 bytes (`composeMsgPacket` rejects more; attempts above 3 append one byte,
  so 158 bytes from the fifth attempt on).
- Channel text: `sendGroupMessage` prefixes `"<node name>: "` and truncates the whole to 160 bytes,
  so the body may use `160 - strlen(node_name) - 2` bytes. The composer counts bytes (UTF-8), not
  characters, and refuses input past the limit.

## Message identity

Reactions address a message by its text and the **sender's** timestamp (the 4-byte little-endian
time at the start of the encrypted payload), never by our receive time.

- Direct messages: `onMessageRecv` passes `sender_timestamp`; `EV_DIRECT_MSG.ts` is that value.
- Channel messages: `EV_CHANNEL_MSG.ts` is our clock. `messages_mesh_device.cpp` recovers the sender
  timestamp by decrypting the raw `GRP_TXT` frame from `EV_RX_RAW` with the channel secret
  (`Utils::MACThenDecrypt`, as `Mesh::onRecvPacket` does) and matching the text.
- Our own messages use a timestamp we choose (strictly increasing) and keep, so retries reuse it and
  reactions to them can be matched.

## Reactions

### MeshCore One (sent and received)

Source: Avi0n/MeshCoreOne `docs/Reactions.md` and `MC1Services/.../ReactionParser.swift`,
`ReactionService.swift` (https://github.com/Avi0n/MeshCoreOne).

```
channel:  @[<target sender>]<emoji>\n<hash>      (MC1 >= 1.4.1)
          <emoji>@[<target sender>]\n<hash>      (older MC1, accepted on receive)
direct:   <emoji>\n<hash>
hash   =  Crockford base32 ("0123456789abcdefghjkmnpqrstvwxyz", MSB first) of the first 5 bytes of
          SHA-256( UTF-8 target text || target sender timestamp as uint32 LE )   -> 8 characters
```

- Target text: the message body (for channels, without `"sender: "`).
- `<emoji>` must be a single emoji; prose ending in a newline and 8 letters is not a reaction.
- Receiving accepts upper case and Crockford's ambiguity folding (O->0, I/L->1).
- Known answer: "Hello" at 1704067200 -> `b45pc4ek` (the example in Reactions.md; in our tests).
- In a channel, the reaction matches only if `<target sender>` equals the message's author too.

### MeshCore Open (received)

Source: zjs81/meshcore-open `lib/helpers/reaction_helper.dart`, emoji table
`lib/widgets/emoji_picker.dart` (MIT) (https://github.com/zjs81/meshcore-open).

```
r:<hash4>:<index2>
hash4  = low 16 bits, 4 lower-case hex, of stableStringHash( decimal ts + [sender name] + first 5
         UTF-16 code units of the target text ); sender name only in channels
index2 = 2 lower-case hex, index into quickEmojis + smileys + gestures + hearts + objects (184)
stableStringHash = Jenkins one-at-a-time over UTF-16 code units, finalised, masked to 30 bits, 0 -> 1
```

We parse and match these so they never show as raw text; we send the MeshCore One form, which
MeshCore Open also understands (`parseReactionMC1`).

A reaction that matches no stored message is dropped (not shown as a bubble). Reactions are
aggregated per emoji under the bubble; ours is highlighted and counted once.

## Replies (MeshCore One quote format)

Source: MeshCoreOne `MentionUtilities.buildReplyText` and `ChatConversationView.handleReply`.

```
@[<name>]\n><first 10 characters of the quoted text>[..]\n<reply body>
```

- `<name>`: the channel author, or the contact's name in a direct chat.
- A leading `@[...]` mention in the quoted text is stripped before taking the snippet; `..` is
  appended when it was longer than 10 characters.
- We count code points where Swift counts grapheme clusters: identical for text without combining
  sequences, a shorter snippet otherwise (still a valid reply for every reader).
- Displayed as a quote block (name + snippet) above the body. A plain `@[Name] text` (MeshCore
  Open's reply) is shown as a mention, not as a quote: it does not say which message it answers.

## Mentions

`@[<node name>]` anywhere in the text (MeshCore One `MentionUtilities.mentionPattern`
`@\[([^\]]+)\]`, also MeshCore Open). Shown as `@Name`; a mention of our node name (case-insensitive)
is highlighted, counts toward the "mentions" notification mode and marks the bubble.

## Channel share link

`meshcore://channel/add?name=<url-encoded name>&secret=<32 hex chars>` (docs.meshcore.io/qr_codes),
shown as a QR code next to the base64 key. Joining accepts the key as base64 or hex (16 or 32 bytes).
Hashtag channels need no key: it is the first 16 bytes of SHA-256("#name").

## Direct message delivery

MeshCore apps (meshcore_py `send_msg_with_retry`, the companion apps) resend a direct message with the
same timestamp and an increasing attempt number, then reset the path (`CMD_RESET_PATH`) and flood.
We do: attempt 1 on the known path, attempt 2 on the path, attempt 3 after resetting the path
(flood); without a known path every attempt floods. Each attempt's expected ack is kept, so a late
ack for an earlier attempt still marks the message delivered. A manual retry starts a new round with
the next attempt numbers. Incoming duplicates (same contact, timestamp and text) are dropped.

## Scope (region) per channel

MeshCore floods can carry a transport code computed with a region key
(`TransportKey = SHA-256("#<region>")[0..15]`, `TransportKeyStore::getAutoKeyFor`). MyMesh uses
`send_scope` when set, else `prefs.default_scope_key`, unless `send_unscoped`. Per channel we offer:
node default, no scope (whole mesh), or a named region; `send_channel` sets `send_scope` /
`send_unscoped` around `sendGroupMessage` and restores what the phone app had set.

## Storage

`/msg_idx` (conversation index) and one append-only log per conversation (`/msg_c<fnv(name)>`,
`/msg_d<6 key bytes>`): message, reaction and state records, folded and compacted on load. At most
100 messages per conversation and 512 KB for all logs (oldest conversation dropped first); the index
is about 180 bytes per conversation, 64 conversations at most (~11 KB).
