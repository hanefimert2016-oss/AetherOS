# Build 106 web compatibility investigation

Both reported pages are explicit anonymous diagnostic targets. The host diagnostics exercise the QuickJS snapshot worker and record the failing script and exception. They do not certify native navigation, iframe support or human verification. The live pages could not be retrieved in the authoring session.

Classic scripts now have a bounded descriptor with their original attributes, parent and position; document.currentScript refers to that element during synchronous evaluation and clears before asynchronous jobs. External script src resolves against the document URL. ES modules return null. Regression tests assert identity, src resolution, dataset, parent, microtask clearing and module semantics. One current tag shares the existing bounded data-script capacity; a full script collection and persistent browsing context are not implemented.

Existing HTTPS, CORS, integrity and resource quotas remain. Real cross-origin frame browsing contexts and general verified form submission are not implemented; production Turnstile cannot be declared working. No verification is bypassed or synthesized. Build 105 clipboard changes are retained. ISO and native visual tests remain separate gates.
