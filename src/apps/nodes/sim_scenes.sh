#!/usr/bin/env bash
# Renders every screen of the Nodes app into sim/out/nodes_*.png (run sim/build.sh first).
set -e
cd "$(dirname "$0")/../../.."
S=sim/build/bml-sim
SALONS="tap:213,72;wait:300"; FIRST_ROW="tap:150,116;wait:400"
$S "open:nodes;shot:nodes_list;key:next;key:enter;wait:300;shot:nodes_detail_chat;key:next;key:next;key:next;key:next;key:next;wait:300;shot:nodes_detail_manage"
$S "open:nodes;key:next;key:next;key:enter;wait:300;shot:nodes_detail_rpt;key:enter;wait:300;shot:nodes_status_wait;wait:1500;shot:nodes_status"
$S "open:nodes;key:next;key:next;key:enter;wait:300;key:next;key:enter;wait:300;shot:nodes_trace_wait;wait:1800;shot:nodes_trace"
$S "open:nodes;$SALONS;shot:nodes_rooms;$FIRST_ROW;shot:nodes_detail_room;key:next;key:next;key:enter;wait:1900;shot:nodes_trace_room"
$S "open:nodes;$SALONS;$FIRST_ROW;key:next;key:enter;wait:1600;shot:nodes_status_room"
$S "open:nodes;$SALONS;$FIRST_ROW;key:enter;wait:300;shot:nodes_login;type:faux;key:enter;wait:200;shot:nodes_login_wait;wait:1200;shot:nodes_login_fail"
$S "open:nodes;$SALONS;$FIRST_ROW;key:enter;wait:300;type:hello;key:enter;wait:1500;shot:nodes_login_ok"
$S "open:nodes;key:enter;wait:400;shot:nodes_me"
$S "open:nodes;key:next;key:enter;wait:300;key:next;key:next;key:next;key:next;key:enter;wait:400;shot:nodes_share"
$S "open:nodes;key:next;key:enter;wait:300;key:prev;wait:200;key:enter;wait:300;shot:nodes_delete"
$S "open:nodes;type:flag;wait:200;shot:nodes_search;key:bs;key:bs;key:bs;key:bs;type:zzz;wait:200;shot:nodes_search_empty"
$S "open:nodes;type:soph;wait:200;key:enter;wait:400;shot:nodes_detail_nopath"
$S "open:nodes;tap:290,72;wait:300;shot:nodes_empty_sensors"
$S "open:nodes;tap:270,36;wait:300;shot:nodes_sort_distance"
BML_NODES_NEW=1 $S "open:nodes;wait:3500;shot:nodes_toast"
BML_NODES_MANY=1 $S "open:nodes;wait:300;shot:nodes_many;key:prev;key:prev;key:prev;key:prev;key:prev;key:prev;key:prev;wait:300;shot:nodes_many_end;key:enter;wait:300;shot:nodes_many_page2"
BML_NODES_TRACE_LOST=1 $S "open:nodes;key:next;key:next;key:enter;wait:300;key:next;key:enter;wait:15000;shot:nodes_trace_lost"
