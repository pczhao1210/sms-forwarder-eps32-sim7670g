# Reliability And Security

## Message Ownership

- A SIM-backed message is admitted only after its local record has been completely written, flushed, reopened and verified. Filtered and invalid messages also require durable admission before SIM deletion.
- History is bounded to 50 records and a 48 KiB file budget. Admission reserves room **per record** for the longest delivery status, retry error and attempt timestamp it may still need. A store of long pending messages can therefore fill before it reaches 50. Only terminal records can be evicted. Rejected messages stay on the SIM for a later scan. Clearing history does not recycle IDs that an outstanding notification might still reference.
- Legacy `forwarded:false` (including records already migrated to `received`) means historical, **delivery unconfirmed**, not pending work. Upgrade does not send these messages. They remain manually forwardable and are evicted oldest-first with other terminal history only under capacity pressure. New `pending_forward`, `retry_scheduled` and `retrying` records remain protected.
- A slot is identified by **both** physical memory (`SM` = SIM, `ME` = modem flash) and index, including zero. Scans select each read/delete memory (`CPMS` mem1) without changing the write or receive preference. A new `+CMTI` revokes older deletion and fragment ownership for that slot. Unknown banks cause a physical-bank rescan, never a guessed index. `+CMS ERROR: 321` (invalid memory index) ends a deletion; other ambiguous failures require rereading and admitting a message before another delete, even if it is a duplicate. See the [SIM767XX manual, §§7.2.2, 7.2.11, 7.2.15](https://files.waveshare.com/wiki/ESP32-S3-SIM7670G-4G/SIM767XX_Series_AT_Command_Manual_V1.01.pdf).
- Indexed and direct PDU reception use the same sender and declared encoding. TP-DCS coding groups determine both the length unit and the decoder: the message-waiting activity bit does not change the alphabet. Unsupported compressed PDUs are not admitted or deleted.
- CMGR/live, batch scans and direct multipart arrivals share the assembly buffer. Conflicting parts are not combined. SIM indices remain until all parts are present and the assembled record is saved. The live fragment buffer is bounded to 128 fragments.
- SIM deletion is separate from delivery. A delete failure or power loss between storing and deletion can cause re-admission. Remote delivery followed by a lost acknowledgement can also be retried. The guarantee is at-least-once, not exactly-once.
- Direct `+CMT` delivery has no guaranteed modem copy. Default `CNMI` setup requests stored `+CMTI` notifications. `READY` and registration do not confirm this setting. On an idle UART the inbox checks it every 30 s, writes the desired setting once on mismatch and verifies it by reading it back. While unconfirmed it requests catch-up scans at most once per minute once PDU mode is available. Startup and explicitly accepted manual scans do not wait for this interval. Buffer exhaustion or power loss can still lose a direct-only message.

On mount failure, first-boot formatting is allowed only after the **entire SPIFFS partition** has been read successfully as erased (`0xff`). SMS recovery tries the primary, backup, temporary and quarantined history, in that order. An I/O or allocation failure is not permission to replace a newer file with an older one. If history exists but cannot be recovered, startup stops before modem and Web services start. Check the serial console, back up the partition and retry after correcting the storage problem; do not upload a blank filesystem to an in-service device.

## Notification Results

At least one enabled channel must acknowledge success. Bark, ServerChan, Telegram, DingTalk and Feishu validate their provider-specific JSON results, not just HTTP 2xx. A custom webhook retains transport-level 2xx semantics. All enabled channels are attempted, but per-channel durable retries are not implemented.

`POST /api/sms/forward` returns **202** with the SMS `id`, `admission` (`queued` or `deferred` for automatic retry) and `delivered:false`. It is not a delivery receipt. The console checks authenticated `GET /api/sms/forward/status?id=N` for the stored `status`, `complete` and `delivered`; a terminal failure is complete but not delivered. Duplicate/ineligible submissions return 409 and a failed initial storage commit returns 500. `POST /api/sms/check` reports a scan started only after a modem transaction actually starts; a busy modem returns 409 without accepting the scan.

Each notification snapshots only provider, TLS and watchdog settings, not the WiFi or Web login. A saved configuration applies to newly admitted work; already queued jobs retain the settings they were admitted with. One SMS cannot be manually forwarded while its delivery or result finalization is active. Automatic SMS retries are limited to three attempts after the initial attempt, and restoration does not grant a fourth attempt. A full queue defers an automatic retry without a flash write or a consumed attempt. With space reserved, the attempt number must be saved before the worker can send. A failed local result commit retries the commit without repeating HTTP in the same running session.

System alerts and reports have bounded in-memory retries. Their jobs are not a flash-backed outbox. Daily reports catch up later on the same date; weekly reports catch up later on Monday. Each uses the local date checked by the scheduler. A date is marked sent only after delivery and a successful statistics save. A backward clock adjustment does not schedule another report for a date at or before that marker. A reboot can still retry a report whose remote delivery preceded its durable marker. Report counters remain cumulative.

Statistics start at zero only if the primary, backup, temporary and quarantined files are **all confirmed absent**. As with configuration, a transient stat/open/read/allocation failure is not permission to load an older candidate or overwrite either copy. Until the baseline is known, SMS delivery continues and new counts stay in RAM, but statistics writes, resets and report scheduling are suspended. The firmware retries recovery up to three times, at least 30 seconds apart. On success it merges the new counts once, retaining the most recent SMS, elapsed uptime and saved report dates. If recovery still fails, back up the flash, repair the storage and restart. Increments held only in RAM do not survive a power loss. The statistics endpoint returns 503 while unavailable; the SMS list and forward-status endpoints remain usable and mark their counters with `stats.ready:false` and `statisticsReady:false`, respectively.

`POST /api/test/notification` returns HTTP 202 with `{ "id": 1, "complete": false }`. Authenticated `GET /api/test/notification?id=1` returns `complete`, named channel `results`, `total`, and `success`. Only the latest test is retained; a second test is rejected while one is outstanding. The Web UI polls this endpoint without blocking UART processing.

## Manual Time Sync

The console submits `POST /api/debug/time?async=1`. HTTP 202 with `id` and `complete: false` means **accepted**, not synchronized. Poll `GET /api/debug/time?id=N` for that ID. A terminal result includes `complete: true`, `success` and `source` (`ntp`, `modem`, or `none`). An already-valid system clock is not evidence that this request succeeded. On NTP timeout or WiFi loss, the firmware tries the modem once for the request; an unset modem clock cannot overwrite a valid system time. Only the latest request is retained: overlapping submissions return 409 and unknown IDs return 404. Both endpoints use the normal Web authentication. Older callers can still use synchronous `POST /api/debug/time` without the query parameter.

## Credentials And Recovery

The Web console defaults to username `admin` and password `admin1234`. The setup AP `SMS-Forwarder-Setup` uses password `12345678`. These fixed defaults do not require serial output, random generation or successful NVS access, and do not change on reboot.

Existing custom Web credentials are preserved on upgrade. For compatibility with the previous random-password implementation, the old NVS `sms-bootstrap/web` entry is read without writing to it. A saved Web password is restored to `admin1234` only when it exactly matches that old generated value; an unavailable NVS record does not block startup or overwrite an unrecognized saved password. Empty Web passwords also receive the default, and repaired credentials enable authentication. An explicitly disabled-auth configuration with complete, non-migrated credentials is preserved. Missing credentials while authentication is enabled fail closed.

Serial access is optional for normal setup. If a custom Web password is forgotten, connect the physical serial console at 115200 baud and send this line to recover access. With the documented default `USB CDC On Boot: Disabled`, use the USB-to-UART interface wired to UART0; native USB CDC requires rebuilding with `Enabled`. See [Firmware Flashing Settings](../../README.md#firmware-flashing-settings).

```text
RESET WEB AUTH
```

Recovery sets the username to `admin`, enables authentication and restores password `admin1234`. It acknowledges the reset only after saving successfully, and does not erase SMS, WiFi settings or other configuration. It does not change the setup AP password. Existing custom passwords are not printed in startup messages or returned by the configuration API.

The default credentials are public and the console uses HTTP Basic authentication. Use it only on a trusted network and do not expose it through router port forwarding. HTTPS verification for outbound notifications does not encrypt the management UI. SPIFFS/NVS are not encrypted by this firmware, and physical flash access can reveal stored secrets.

## Safe Configuration Updates

Before replacing the saved configuration, the writer verifies the temporary file's bytes and reopens it using the same JSON parser, capacity and field checks as startup. If a large filter list cannot be reloaded, saving fails and the previous configuration remains authoritative.

Only confirmed absence of **all** configuration candidates permits writing first-boot defaults. A missing or provably invalid primary can recover from a valid backup, temporary or quarantined file, in that order. A stat/open failure, premature EOF or parser memory exhaustion stops startup rather than replacing the file or starting the network with default credentials. If no valid candidate exists, preserve the partition and repair the configuration offline. Web saves stage a candidate in RAM; a save failure leaves the running configuration untouched and does not invoke startup recovery.

`GET /api/config` does not return saved WiFi passwords, provider keys/tokens/chat IDs, provider URLs/webhooks, or APN credentials. It supplies `hasPassword`, `hasKey`, `hasToken`, `hasChatId`, `hasUrl`, `hasWebhook`, `hasApnUser`, and `hasApnPass` flags on the relevant objects. Responses are marked `Cache-Control: no-store`.

Sensitive form fields use an action parameter named `<field>Action`. For example, `barkKeyAction` accepts `keep`, `replace`, or `clear`. `replace` requires a nonempty value in `barkKey`; `clear` removes the saved value. For older clients without an action parameter, a nonempty value replaces and an absent/empty value keeps the existing value. To clear intentionally, send the explicit action. The current UI exposes all three actions.

Configuration form checkboxes are parsed by value. `true`, `1`, and `on` enable; `false`, `0`, and `off` disable. Missing checkboxes are unchecked; an invalid value rejects the entire save. This applies to WiFi DNS, notifications, LEDs, battery, network, filters and system settings (including Web authentication). It does not change the keep/replace/clear semantics for credentials. The LED setting controls the firmware's RGB output, not every indicator on the board.

All six unchecked notification channels stay disabled even when credentials are retained. When enabling a channel, supply its required credentials and endpoint or keep their saved values. A Bark/ServerChan URL may be cleared while disabling that channel, but **not** while enabling it: a retained private key is never redirected to a public fallback. Telegram retains its existing default API host when its optional base URL is empty; token and chat ID are still required. `/api/forward-status` lists all enabled platforms; notification test results report the channels in the job snapshot, not subsequent changes to the form.

## Verified HTTPS

HTTPS requests verify the certificate chain and hostname using the root certificate bundle in the pinned Arduino-ESP32 core. The system clock must be set by NTP or the modem; invalid time or a failed certificate check fails delivery without `setInsecure()` fallback. Explicit `http://` endpoints remain available for local integrations but are unencrypted. Automatic redirects are disabled, so configure the final endpoint URL.

For a private CA:

1. Provision a PEM CA certificate or PEM CA chain as `/private-ca.pem` in SPIFFS, up to 16 KiB. This is the CA certificate, not a private key.
2. Set `tls.privateCaHost` in the stored configuration or the Web form's Private CA hostname field to the exact DNS hostname. Do not include a scheme, path or port.
3. Use an `https://` URL with that hostname and a matching server certificate. Only that hostname uses the private CA; other hosts keep using the built-in public roots.
4. Clear the private CA hostname to return to public-root verification. A missing/invalid private CA file fails closed for its selected host.

When using an Arduino filesystem-image uploader, include the PEM file in the sketch's data directory during commissioning. Uploading a filesystem image can overwrite existing configuration and SMS history; do not upload the example data image over an in-service device without arranging preservation of its data.

### Configurable Handshake Timeout

The notification form's **HTTPS TLS handshake timeout (s)** accepts whole seconds from **1 to 60**, default **5**. It controls only the TLS handshake, not DNS, TCP connection setup or response reads. The stored/exported field is `tls.handshakeTimeoutSeconds`; the notification form/API parameter is `tlsHandshakeTimeoutSeconds`. A missing field in an older configuration loads as 5 seconds; an older API client omitting the parameter preserves the saved value. Invalid types, out-of-range values and unsafe TLS/watchdog combinations are rejected rather than silently truncated.

The watchdog timeout must be at least `handshakeTimeoutSeconds + 5`. For example, a 30-second handshake needs a watchdog timeout of at least 35 seconds; 60 seconds needs 65. Increase the watchdog in System settings first. With the default 30-second watchdog, the maximum allowed handshake is 25 seconds. Neither the watchdog nor the handshake setting is silently relaxed. Lowering the watchdog is also rejected while notifications are reserved, queued, running or awaiting result finalization: a failed system report can still be requeued with its original TLS timeout. Changes to the handshake setting apply to newly queued jobs.

TCP connection and read-idle limits remain 2 seconds. HTTPS I/O checks use a budget of `max(10, handshakeTimeoutSeconds + 5)` seconds, so a longer configured handshake is not cut off by the old 10-second budget. Plain HTTP retains its 10-second I/O budget. Responses remain limited to 4096 decoded bytes and 12288 incoming headers/framing/body bytes; crossing either limit is a failure, even for a custom webhook. Notifications and network diagnostics use the same TLS setting and feed the watchdog before/after blocking requests.

These are not strict end-to-end deadlines on SDK DNS/internal blocking; the five-second watchdog margin is not a guarantee against slow/unavailable DNS. Test those conditions and the minimum watchdog setting on the actual board. Manual network diagnostics run synchronously and make two separate HTTPS connections (reachability probe, then HTTP request), so long settings can delay main-loop services during diagnostics. The notification test button now waits for the backend job's completion or an explicit connection/status error instead of declaring failure after 90 seconds. Refreshing the page stops that frontend wait, not the queued delivery.

HTTP `-1` is a generic connection failure, even though the Arduino core calls it "connection refused". It does not prove that the server refused TCP. Failures at about 3 seconds on older firmware can be the previous handshake limit, but DNS/TCP failures can look similar. Connection failures log `connect_timeout_ms` and, for HTTPS, the effective `handshake_timeout_ms` and `request_timeout_ms`, along with available `tls_code` and `received_bytes`. The main error retains `code`, `err`, `provider`, `phase`, `transport` and `elapsed_ms`; additional `HTTP detail` entries identify the provider and stay below the Web log's 200-byte message limit. Read all adjacent entries for that provider. Raw response bodies and credential-bearing URLs are not logged.

Notification HTTP traffic uses the ESP32 Wi-Fi connection, not the SIM7670G data context. SIM `READY`, registration and signal AT replies do not verify the push path. If failures persist, run Web network diagnostics against the configured service's root URL (without the device key), check the device's Wi-Fi/DNS and system time, and retain the complete HTTP detail entries. A successful desktop request is useful evidence about the server, but does not verify the device's network or certificate bundle. Do not disable certificate verification to work around connection failures.

### Shorter Trusted Chains And Root Updates

The 2026-10-02 investigation inspected the actual certificate bundle in the locally installed ESP32 core **3.3.11** used for the new build: 150 trust anchors, including **ISRG Root X1 and ISRG Root X2**, but not **Root YE**. The embedded X2 public key exactly matches the official current certificate; its SHA-256 SPKI fingerprint is `762195c225586ee6c0237456e2107dc54f1efc21f61a792ebd515913cce68332`.

For the tested Let's Encrypt YE2 certificate, both a live TLS 1.2 connection trusting only X2 and offline hostname/chain validation of the shorter chain succeeded:

```text
Server sends: leaf -> YE2 -> Root YE (cross-signed by X2)
Device trusts: ISRG Root X2
```

This removes the final X2 certificate cross-signed by X1 from the served chain. It establishes trust compatibility, not a measured ESP32 speedup. A verifier may already stop at a known trust anchor, so fewer transmitted certificates do not necessarily mean the same reduction in signature checks. The shortened chain has not been deployed to the live server by this repair.

[Let's Encrypt's official certificate page](https://letsencrypt.org/certificates/) lists this X2 alternate chain and the new Root YE. At the time of checking, YE was listed as an upcoming root, not yet included in root-program trust stores. No additional trust anchor needs to be compiled into this firmware for the tested chain: the existing X2 anchor can validate it. Leaf/intermediate renewal on the server does not require embedding those certificates in the device. Keep using the SDK's maintained full public-root bundle; do not replace it with a pinned leaf certificate or automatically add a newly published root. These findings concern the tested chain and exact core bundle, not an audit of every public CA.

If Caddy obtains the certificate, merge this setting into the **existing ACME issuer configuration** that manages it, retaining the existing DNS challenge and other issuer options:

```caddyfile
tls {
    issuer acme {
        preferred_chains {
            root_common_name "ISRG Root X2"
        }
    }
}
```

See [Caddy's ACME issuer documentation](https://caddyserver.com/docs/caddyfile/directives/tls#acme). Prefer the explicit X2 root over unconditional `smallest`, which can select a chain ending at a root the device does not trust. For a shared wildcard certificate, adjust the policy that actually obtains that certificate, not merely an unrelated hostname's site block. Chain selection takes place during certificate acquisition/renewal; changing configuration does not itself rewrite a certificate already in storage. Validate the Caddy configuration, follow the server's normal renewal/reload process without deleting its certificate storage, and inspect the newly served chain with `openssl s_client -showcerts` before testing the device. Older clients that only trust X1 may need the longer compatibility chain.

## Network And Power

Saving network settings returns `restartRequired: true`. The SIM reset action requests serialized modem reinitialization, rather than claiming an immediate change while a transaction owns the UART. Data activation waits for registration/roaming policy and successful APN/authentication acknowledgements. CS and EPS registration are tracked separately: roaming in either domain counts, and a failed query does not clear that domain's last observation. An unknown query result is not treated as proof that data is off. The firmware does not issue `CGATT=0` to disable data because that can disrupt LTE SMS registration.

Both status endpoints retain `dataPolicy` and `dataAttached`. `dataActivationAllowed` uses the same registration/roaming decision as network maintenance; it is **permission**, not an acknowledgement from the modem. `dataAttachmentKnown` qualifies the cached `CGATT` value. `dataContextActive` is the last acknowledged/observed CID 1 state (`true`, `false`, or `null` for unknown). A detach can satisfy an off policy without providing a CID observation. Reading the dashboard does not send AT commands. WiFi is the notification transport regardless of these fields.

PDP credentials use PAP when an APN username is supplied. SIM767XX `AT+CGAUTH` write syntax places the password before the username: `AT+CGAUTH=1,1,"password","username"`. Empty credentials send `AT+CGAUTH=1,0`. Values are limited to 64 printable ASCII bytes and cannot contain quotes or backslashes. CHAP selection is not exposed. Reference: [SIM767XX AT Command Manual V1.01, section 5.2.10](https://files.waveshare.com/wiki/ESP32-S3-SIM7670G-4G/SIM767XX_Series_AT_Command_Manual_V1.01.pdf).

Critical battery protection is independent of notification preferences. It requires an available battery reading and does not force sleep while charging or reported fully charged. The actual thresholds, charging indication and wake behavior still require board-specific testing, especially on V2 pin mappings.

Outbound SMS accepts a positive-length numeric destination with an optional leading `+`, up to 20 digits, and valid UTF-8 content fitting 70 UTF-16 code units / 140 UCS2 bytes. Supplementary characters consume two units. No automatic multipart-send feature is provided.
