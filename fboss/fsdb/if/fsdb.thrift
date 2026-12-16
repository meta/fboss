package "facebook.com/fboss/fsdb"

namespace py3 neteng.fboss
namespace py neteng.fboss.fsdb
namespace py.asyncio neteng.fboss.asyncio.fsdb
namespace cpp2 facebook.fboss.fsdb
namespace go facebook.fboss.fsdb

include "common/fb303/if/fb303.thrift"
include "fboss/fsdb/if/fsdb_common.thrift"
include "fboss/fsdb/if/fsdb_oper.thrift"
include "thrift/annotation/cpp.thrift"

cpp_include "folly/container/F14Map.h"
cpp_include "folly/FBString.h"

struct OperPublisherInfo {
  1: fsdb_common.PublisherId publisherId;
  2: fsdb_oper.PubSubType type;
  3: fsdb_oper.OperPath path;
  4: bool isStats;
  5: bool isExpectedPath;
  // Timestamps
  6: optional i64 connectedAt; // epoch seconds, when publisher connected
  7: optional i64 initialSyncCompletedAt; // epoch ms, when first update was fully processed
  8: optional i64 lastUpdateReceivedAt; // epoch ms, when last data update was received
  9: optional i64 lastHeartbeatReceivedAt; // epoch ms, when last heartbeat was received
  10: optional i64 lastUpdatePublishedAt; // epoch ms, when last update was applied to storage
  // Counts
  11: optional i64 numUpdatesReceived; // cumulative count of data updates received
  12: optional i64 receivedDataSize; // cumulative bytes received from this publisher
}

// could probably reuse types between get/subscribe here, but easier
// to have different types if the apis end up diverging.
struct OperGetRequest {
  1: fsdb_oper.OperPath path;
  2: fsdb_oper.OperProtocol protocol = fsdb_oper.OperProtocol.BINARY;
}

struct OperGetRequestExtended {
  1: list<fsdb_oper.ExtendedOperPath> paths;
  2: fsdb_oper.OperProtocol protocol = fsdb_oper.OperProtocol.BINARY;
}

struct OperSubscriberInfo {
  1: fsdb_common.SubscriberId subscriberId;
  2: fsdb_oper.PubSubType type;
  3: optional fsdb_oper.OperPath path;
  4: bool isStats;
  5: optional list<fsdb_oper.ExtendedOperPath> extendedPaths;
  6: optional i64 subscribedSince;
  // Paths for Patch apis
  // TODO: replace path above
  7: optional map<fsdb_oper.SubscriptionKey, fsdb_oper.RawOperPath> paths;
  8: optional i64 subscriptionUid;
  9: optional i32 subscriptionQueueWatermark;
  10: optional i32 subscriptionChunksCoalesced;
  11: optional i64 enqueuedDataSize;
  12: optional i64 servedDataSize;
  // Timestamps
  13: optional i64 initialSyncCompletedAt; // epoch ms, when first chunk was served
  14: optional i64 lastUpdateEnqueuedAt; // epoch ms, when last update was enqueued to pipe
  15: optional i64 lastUpdateWrittenAt; // epoch ms, when last update was yielded to stream
  16: optional i64 lastHeartbeatSentAt; // epoch ms, when last heartbeat was sent
  17: optional i64 lastEnqueuedUpdatePublishedAt; // epoch ms, publisher timestamp of last enqueued update
  // Counts
  18: optional i64 numUpdatesServed; // cumulative count of updates served
  19: optional fsdb_common.SubscriberId configKey; // server-only
  // Serve interval in seconds granted by the server (rounded up, clamped);
  // absent means the subscription is served at the default interval.
  20: optional i32 serveIntervalSec;
  // Client address and port, as seen by the server
  21: optional string peerAddress;
  22: optional i64 requestReceivedAt; // epoch ms, when the server read the subscribe request
  23: optional i64 registeredAt; // epoch ms, when the subscription was registered
  // epoch ms, when the first item (update or heartbeat) was yielded to stream
  24: optional i64 firstUpdateWrittenAt;
}

// Why a subscription stream ended, as recorded by the server.
enum SubscriptionEndReason {
  // Client cancelled the stream.
  CLIENT_CANCELLED = 0,
  // Stream torn down with no recorded reason, e.g. cancelled between items or
  // never started.
  TORN_DOWN = 1,
  // Server completed the stream.
  SERVER_CLOSED = 2,
  // Subscriber fell behind and its serve queue filled up.
  SERVE_QUEUE_FULL = 3,
  // ALL_PUBLISHERS_GONE or PUBLISHER_GR_DISCONNECT.
  PUBLISHERS_GONE = 4,
  // Any other error.
  ERROR = 5,
  // Subscribe request rejected before the subscription was registered.
  REJECTED = 6,
}

// A subscription that has ended, as kept in the server's recent-ends history.
struct OperSubscriptionEndInfo {
  // Subscription info at end time, with served stats when known and without
  // configKey
  1: OperSubscriberInfo info;
  2: i64 endedAt; // epoch ms
  3: SubscriptionEndReason endReason;
  // FsdbErrorCode name, when the stream ended with an FsdbException
  4: optional string errorCode;
  // Exception message, when the stream ended with an exception
  5: optional string errorMessage;
  // For an ID_ALREADY_EXISTS rejection, the subscription holding the ID
  6: optional OperSubscriberInfo conflictingSubscription;
  // Paths dropped from a REJECTED row's info and conflictingSubscription to
  // bound the history's memory
  7: optional i32 omittedPathCount;
}

@cpp.Type{template = "folly::F14FastMap"}
typedef map<
  fsdb_common.PublisherId,
  list<OperPublisherInfo>
> PublisherIdToOperPublisherInfo
@cpp.Type{template = "folly::F14FastMap"}
typedef map<
  fsdb_common.SubscriberId,
  list<OperSubscriberInfo>
> SubscriberIdToOperSubscriberInfos

service FsdbService extends fb303.FacebookService {
  // OperState APIs

  fsdb_oper.OperPubInitResponse, sink<
    fsdb_oper.OperState throws (1: fsdb_common.FsdbException e),
    fsdb_oper.OperPubFinalResponse throws (1: fsdb_common.FsdbException e)
  > publishOperStatePath(1: fsdb_oper.OperPubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.OperState throws (1: fsdb_common.FsdbException e)
  > subscribeOperStatePath(1: fsdb_oper.OperSubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperPubInitResponse, sink<
    fsdb_oper.OperDelta throws (1: fsdb_common.FsdbException e),
    fsdb_oper.OperPubFinalResponse throws (1: fsdb_common.FsdbException e)
  > publishOperStateDelta(1: fsdb_oper.OperPubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.OperDelta throws (1: fsdb_common.FsdbException e)
  > subscribeOperStateDelta(1: fsdb_oper.OperSubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.OperSubPathUnit throws (1: fsdb_common.FsdbException e)
  > subscribeOperStatePathExtended(
    1: fsdb_oper.OperSubRequestExtended request,
  ) throws (1: fsdb_common.FsdbException e);

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.OperSubDeltaUnit throws (1: fsdb_common.FsdbException e)
  > subscribeOperStateDeltaExtended(
    1: fsdb_oper.OperSubRequestExtended request,
  ) throws (1: fsdb_common.FsdbException e);

  // OperStats APIs

  fsdb_oper.OperPubInitResponse, sink<
    fsdb_oper.OperState throws (1: fsdb_common.FsdbException e),
    fsdb_oper.OperPubFinalResponse throws (1: fsdb_common.FsdbException e)
  > publishOperStatsPath(1: fsdb_oper.OperPubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.OperState throws (1: fsdb_common.FsdbException e)
  > subscribeOperStatsPath(1: fsdb_oper.OperSubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperPubInitResponse, sink<
    fsdb_oper.OperDelta throws (1: fsdb_common.FsdbException e),
    fsdb_oper.OperPubFinalResponse throws (1: fsdb_common.FsdbException e)
  > publishOperStatsDelta(1: fsdb_oper.OperPubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.OperDelta throws (1: fsdb_common.FsdbException e)
  > subscribeOperStatsDelta(1: fsdb_oper.OperSubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.OperSubPathUnit throws (1: fsdb_common.FsdbException e)
  > subscribeOperStatsPathExtended(
    1: fsdb_oper.OperSubRequestExtended request,
  ) throws (1: fsdb_common.FsdbException e);

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.OperSubDeltaUnit throws (1: fsdb_common.FsdbException e)
  > subscribeOperStatsDeltaExtended(
    1: fsdb_oper.OperSubRequestExtended request,
  ) throws (1: fsdb_common.FsdbException e);

  fsdb_oper.OperState getOperState(1: OperGetRequest request) throws (
    1: fsdb_common.FsdbException e,
  );
  fsdb_oper.OperState getOperStats(1: OperGetRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  list<fsdb_oper.TaggedOperState> getOperStateExtended(
    1: OperGetRequestExtended request,
  ) throws (1: fsdb_common.FsdbException e);
  list<fsdb_oper.TaggedOperState> getOperStatsExtended(
    1: OperGetRequestExtended request,
  ) throws (1: fsdb_common.FsdbException e);

  // New Oper APIs
  // TODO: phase out above apis
  fsdb_oper.OperPubInitResponse, sink<
    fsdb_oper.PublisherMessage throws (1: fsdb_common.FsdbException e),
    fsdb_oper.OperPubFinalResponse throws (1: fsdb_common.FsdbException e)
  > publishState(1: fsdb_oper.PubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperPubInitResponse, sink<
    fsdb_oper.PublisherMessage throws (1: fsdb_common.FsdbException e),
    fsdb_oper.OperPubFinalResponse throws (1: fsdb_common.FsdbException e)
  > publishStats(1: fsdb_oper.PubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.SubscriberMessage throws (1: fsdb_common.FsdbException e)
  > subscribeState(1: fsdb_oper.SubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.SubscriberMessage throws (1: fsdb_common.FsdbException e)
  > subscribeStats(1: fsdb_oper.SubRequest request) throws (
    1: fsdb_common.FsdbException e,
  );

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.SubscriberMessage throws (1: fsdb_common.FsdbException e)
  > subscribeStateExtended(1: fsdb_oper.SubRequest request);

  fsdb_oper.OperSubInitResponse, stream<
    fsdb_oper.SubscriberMessage throws (1: fsdb_common.FsdbException e)
  > subscribeStatsExtended(1: fsdb_oper.SubRequest request);

  // Append paths to an already-created patch subscription (state / stats trees),
  // located by subscriptionUid (from OperSubInitResponse). Added paths get a
  // full-state initial sync then incremental patches on the existing stream.
  fsdb_oper.AddPatchSubscriptionPathsResponse addStatePatchSubscriptionPaths(
    1: fsdb_oper.AddPatchSubscriptionPathsRequest request,
  ) throws (1: fsdb_common.FsdbException e);

  fsdb_oper.AddPatchSubscriptionPathsResponse addStatsPatchSubscriptionPaths(
    1: fsdb_oper.AddPatchSubscriptionPathsRequest request,
  ) throws (1: fsdb_common.FsdbException e);

  // Custom Oper getters: add specific state getters here if
  // desired.

  // FSDB Management Plane related ------------------------------------------

  // Oper related

  PublisherIdToOperPublisherInfo getAllOperPublisherInfos() throws (
    1: fsdb_common.FsdbException e,
  );
  PublisherIdToOperPublisherInfo getOperPublisherInfos(
    1: fsdb_common.PublisherIds publisherIds,
  ) throws (1: fsdb_common.FsdbException e);

  SubscriberIdToOperSubscriberInfos getAllOperSubscriberInfos() throws (
    1: fsdb_common.FsdbException e,
  );
  SubscriberIdToOperSubscriberInfos getOperSubscriberInfos(
    1: fsdb_common.SubscriberIds subscriberIds,
  ) throws (1: fsdb_common.FsdbException e);

  // Recently ended subscriptions, oldest first
  list<OperSubscriptionEndInfo> getSubscriptionHistory() throws (
    1: fsdb_common.FsdbException e,
  );
}
