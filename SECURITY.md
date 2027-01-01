# Security

Macha is a trusted shared-key cluster. Anyone with the cluster key can authenticate as a node and access cluster data. Do not give the key to an untrusted machine.

Generate at least 256 bits of random key material and protect the file:

```sh
openssl rand -hex 32 > /etc/macha.key
chmod 600 /etc/macha.key
```

The key is never sent over the network. Every node must nevertheless have the same key contents.

## Cryptography

No RSA is used or accepted anywhere in the cluster.

- **Transport** is Dannan 0.13.1. Its authentication key and the cluster id are
  derived from the cluster key with HKDF-SHA256. Every connection runs an
  ephemeral X25519 exchange and protects each frame with AES-256-GCM under
  directional session keys. With key custody configured (`custody.credential`,
  a systemd credential), each node also has an ES256 or Ed25519 identity key.
  The exchange is classical, not post-quantum.
- **Storage** is Dagda 0.6.1. It seals extents, cache objects and metadata at
  rest with AES-256-GCM under a key derived from the cluster key.
- **Macha's own** uses are SHA-256 object ids and integrity checks, HKDF-SHA256
  domain-separated keys, HMAC-SHA256 artwork signatures, AES-256-GCM for the
  sealed user table, and scrypt for passwords, all through OpenSSL.

Each peer pair uses one connection per transport lane: CONTROL, and DATA for
object payloads. The exchange has forward secrecy against later disclosure of
the cluster key, provided the endpoints and their ephemeral secrets were not
compromised while the session was live.

## Network exposure

The protocol is authenticated; still restrict it with the host/network firewall. A node is dialled at its advertised address unless it declares, or is found by a dial-back probe, to accept no inbound connections (`network.inbound_capable`); such a node dials its peers itself and is never dialled. Two nodes that both accept no inbound connections cannot reach each other. Optional UPnP IGD port mapping (`network.upnp`) is the only NAT assistance; there is no relay or anonymity layer.

For Internet deployment use routable addressing, explicit forwarding, or a private routed overlay such as WireGuard.

The HTTP API is separate from the authenticated cluster protocol. It binds to loopback (127.0.0.1) by default and serves no TLS: put a TLS proxy in front of it to expose it, with an ECDSA or Ed25519 certificate and no RSA-signed certificate in the chain it serves, and restrict it with the host/network firewall.

A node makes outgoing HTTPS calls to third parties: metadata providers (TMDB, MusicBrainz, Open Library), live HTTP sources, and network streams read by the live ingest, which verifies the server's name. Their certificates are theirs and may be RSA; that is accepted on those connections only.

## HTTP accounts and roles

The shared cluster key authenticates *nodes*. It says nothing about *people*, and the HTTP API has its own identity model.

Every API route requires a session bearer token from `POST /api/v1/session`. The exceptions are that route itself, `GET /api/v1/health` (service name, readiness and running version only), the web client's static files when a web root is configured, and the capability URLs for streams and artwork described below. A session is minted either from a username and password, or -- when `session.allow_anonymous` is on -- with no credentials at all, in which case it is bound to the `anonymous` account. Each session carries the roles of the account behind it, and every route is gated on those roles in one place before dispatch.

Roles are capabilities rather than a ladder: `view_status` sees cluster health, `media_viewer` reads and plays media, `importer` acquires, `manager` changes files/namespaces/catalogue matches and resets cluster identity associations, `manage_users` administers accounts. `importer`, `manager` and `manage_users` each imply `media_viewer`, which implies `view_status`; nothing else implies anything. `view_status` is grantable alone, so health can be exposed without exposing media.

The node that founds a cluster starts only once its operator has run `macha-users <state_path> <cluster.key> init`, which asks for root's password and creates `root` (every role) and `anonymous` (`media_viewer`). Only the password's hash is stored; it is never generated or written down in clear. Neither account can be renamed or deleted. `session.allow_anonymous` (on by default) is the only way to an anonymous session: set it to `false` to close it. While it is on, the `anonymous` account's roles decide what an unauthenticated television can reach. `anonymous` never has a password, so no credential reaches it.

### Losing the root password

There is no recovery key and no recovery endpoint, deliberately. Reset the password on any node, with that node stopped:

```
macha-users <state_path> <cluster.key> passwd root
```

It replicates to the rest of the cluster when the node starts. An account holding `manage_users` can also reset it through the API without stopping anything.

The reasoning, since the absence is a decision rather than an omission: a recovery key would have to be presentable without an account to be useful, which means a standing unauthenticated path to the most privileged account in the cluster, on a surface that includes an offsite node. The only party who could present one is the operator, who already has root on a node - where the command above does the same job and needs no secret to have survived months in a drawer. Anyone able to use a recovery key could use `macha-users` instead, so the key adds exposure and no capability.

`macha-users` is not itself a weakness. It needs write access to the node's state directory and the cluster key to unseal it, which is root on a node - and per the trust model above, that party already has every byte in the cluster and can join it as a node. Creating themselves an account is a lateral move inside a compromise that is already total, the same way `passwd` is on any Unix host.

Passwords are scrypt-hashed with per-record parameters and never leave a node: no API route reads one back. The user table replicates to every node, including any offsite one, and is sealed at rest under a key derived from the cluster key. That is protection against a stolen disk, not against the cluster key: per the trust model above, anyone holding the key already has everything.

Verifying a password reads only the local node's replica, so authentication keeps working on a node that is partitioned or whose metadata has gone read-only. The corollary is that a partition admits account writes on both sides and resolves them last-write-wins, so a simultaneous change on both sides loses one. This is deliberate: refusing account changes without quorum would mean being unable to fix an account precisely when the cluster is unhealthy.

A password change, a role change or a deletion retires every session that account had minted, on every node, as the updated record propagates. That includes a recovery reset, so anyone signed in as root when it happens is signed out.

At least one account always holds `manage_users`. Removing the role from the last account that has it, or deleting that account, is refused - root included, whose roles are otherwise ordinary. The invariant is about the role rather than any particular account, so it moves as the role moves.

Playback control requests use the ordinary API Bearer token. A successful session returns a separate high-entropy capability in each stream URL because native media players cannot reliably attach the permanent API header to every playlist, fragment and range request. Treat the returned stream URL as a temporary bearer secret: anyone who has it can read that session's media until the session is deleted or expires. Capability URLs are scoped to one playback session and generated HLS generation; they do not authenticate cluster RPC or catalogue mutation. Catalogue artwork URLs likewise need no header: each carries an HMAC signature under a cluster-key-derived key and an expiry bucketed to `catalogue.api.artwork_capability_ttl_ms` (30 days by default), so anyone holding one can fetch that artwork until it expires.

## Key loss and compromise

Losing the cluster key makes encrypted cluster data unrecoverable. Back it up separately.

Compromise lets an attacker join the trusted cluster from that point onward. Macha has no online cluster-key rotation and no per-node revocation.

Forward secrecy protects old transport captures; it does not protect stored encrypted data from someone who later obtains both that data and the cluster key-derived storage key.

## Metadata safety

Any node accepts a metadata commit on its own; nothing waits for a majority or for peer copies. Separated nodes can therefore each keep writing and produce divergent valid histories. That is an availability decision with a safety consequence: divergence is preserved and reconciled rather than resolved by discarding a branch. When the nodes meet, their heads are merged, incompatible alternatives become durable first-class conflicts, and no branch is silently chosen. See [Metadata replication and reconciliation](docs/metadata.md).

`macha-metadata-repair` inspects a stopped replica's heads and can carry an acceptance certificate to a replica that already holds the record. It cannot choose between branches.

Keep cluster policy identical on every node. Failure-domain labels affect placement only; they are trusted operator configuration, not a security boundary.

## Reporting

Use the repository's private security-reporting mechanism where available. Do not publish exploit details, real keys or private data in an issue.
