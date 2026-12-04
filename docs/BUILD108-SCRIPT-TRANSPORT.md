# Build 108 - classic script transport

Build 107 host diagnostics identified real HTTP 302 on the Publish Turnstile API script and a separate TypeError (reading length of undefined) in the Olimpiyat vendor module.

The new classic-root loader follows at most five HTTPS same-host redirects using the existing authenticated TLS transport. It requires JavaScript MIME, carries no cookies or credentials, does not alter module/CORS/SRI loading, and permits cross-origin classic roots only under an exact authenticated document CSP source rule. Ambiguous CSP or meta policies do not qualify for this new path. The final script URL is passed to the JS worker. The host diagnostic follows same-host classic redirects and records the bounded context of public script exceptions.

This fixes a concrete unsupported transport path, not Cloudflare's full active iframe or human-verification lifecycle. The older iframe preview remains read-only; scripts running in child contexts, persistent browser execution, cross-frame communication and actual form interaction remain missing. No challenge is bypassed or faked. Host diagnostic success is not native browser certification.
