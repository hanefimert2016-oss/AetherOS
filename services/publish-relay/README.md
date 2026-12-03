# FalconOS review relay (deployment required)

This Worker replaces end-user GitHub credentials with a random one-use code. The proposed domain is publish.falconos.tech, not a claim of an existing DNS route. A modern external browser solves Turnstile; Falco's current JavaScript engine cannot solve it. The user takes the code to Codedium F10 and submits a public FAPP review. No package is automatically published.

Owner setup (Cloudflare free Workers + D1; quotas also depend on GitHub):
1. Create a Worker/D1 database: `npx wrangler d1 create falconos-publish`. Put the returned database ID into wrangler.toml.
2. Create a Turnstile widget restricted to publish.falconos.tech. Set the public site key in wrangler.toml. Attach the custom domain in a Cloudflare zone you control.
3. In GitHub create a fine-grained token restricted to FalconOS-Marketplace, Issues read/write and metadata read only. Never grant contents write or organization admin. Use Cloudflare encrypted secrets, not source:
   `npx wrangler secret put GITHUB_TOKEN`
   `npx wrangler secret put TURNSTILE_SECRET`
   `npx wrangler secret put IP_HASH_SECRET` (generate a random long secret locally).
4. `npx wrangler d1 execute falconos-publish --remote --file=schema.sql`; `npx wrangler deploy`.
5. Test using a disposable reviewed package, verify the resulting GitHub issue manually. Native endpoint requires HTTPS and a 201 response; no redirects. An alternate domain requires the native FALCON_PUBLISH_HOST compile setting and UI label update.

Limits: one-use code expires in 10 minutes, per-IP and daily global limits, payload 8 KiB, canonical FAPP validation and SHA-256, deduplication, no arbitrary upstream URL, no token forwarding, no direct Releases writes. D1 provides atomic code consumption and quotas. A failed/uncertain upstream issue attempt remains reserved to avoid duplicates; maintainer checks GitHub before clearing pending submissions. Test fixtures mock Cloudflare D1 and GitHub. Production credentials and actual deployment are not included. Consider Cloudflare edge rate limits and monitor abuse before public launch.

## Phone-only deployment

On the FalconOS repository, set Actions secrets CLOUDFLARE_API_TOKEN (short-lived, narrowly scoped deployment token), CLOUDFLARE_ACCOUNT_ID (account ID), TURNSTILE_SITE_KEY (public widget key). Scope the deployment API token to the correct account and falconos.tech zone: Workers creation/admin, D1 Write, Workers Routes Write, Zone Read. Use no Global API Key. The deploy/publish-relay branch push starts the workflow. It intentionally stops after tests if the three configuration values are absent. After setting them, rerun the failed job. The job creates or reuses the named D1 database, runs idempotent schema, deploys the Worker/custom domain, and creates a random IP_HASH_SECRET only if absent. Then add GITHUB_TOKEN (Marketplace Issues write only) and TURNSTILE_SECRET directly to Worker Settings > Variables and Secrets as encrypted Secret types. Do not place these two secrets in Actions or source. Remove the short-lived deployment API token from Actions and revoke it after successful setup. Check /healthz and verify a real Turnstile/review submission separately. No production deployment is claimed until authorized and verified.
