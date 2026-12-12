# ForeverBot Creator - Security

* **Caller identity**: always the session the command / add-on frame arrived on. No payload field names an account.
* **Ownership**: target companion resolved among the caller's own companions, then re-checked by GUID; foreign bots look
  like "not found".
* **Permissions**: player commands need `RBAC_PERM_JOIN_NORMAL_BG` (the same as the existing `.bot` commands), GM
  commands `RBAC_PERM_COMMAND_GM`. Granular Creator RBAC ids are *not* added (they belong in core `RBAC.h`, which another
  open branch is changing) - see FEATURE_MATRIX.
* **Input limits**: argument line <= 256 bytes and <= 16 tokens; names via core `CheckPlayerName`; surname <= 48 UTF-8
  characters, valid UTF-8, no control characters, no `|`, no leading/trailing/double spaces; look list <= 32 values,
  each <= 255 and checked against DB2 (`ChrCustomizationReq` dependencies included).
* **Rate limit**: `MaxRequestsPerMinute` per account, commands and add-on together, bounded memory (4096 accounts).
* **Replay**: add-on mutations carry a request id (1-16 alphanumerics); the same id within 120 s answers
  `DUPLICATE_REQUEST` (64 ids per account kept).
* **Costs**: clamped, overflow-checked; charged before the write, refunded on failure. A failed write whose payer has
  gone offline logs `RECOVERY_REQUIRED` with the amount (manual refund needed).
* **Audit**: `playerbot_v2_creator_audit` (values escaped). Rejections that matter for security are audited at most 10
  per minute per account to keep spam out of the table.
* **Add-on first-time players**: `CREATOR_CAPS_REQ`, `CREATOR_OPTIONS_REQ`, `CREATOR_NAMECHECK_REQ`,
  `CREATOR_CREATE_REQ` pass the "owns at least one bot" gate in `OnAddonWhisper`; rename / surname / look do not.
