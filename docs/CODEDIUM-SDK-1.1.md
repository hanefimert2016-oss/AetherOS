# CodeDium SDK 1.1 — Build 101

The native FAPP/1 interpreter now has an application-local bounded integer SDK. No arbitrary shell expansion, network API, native machine-code execution, or general process sandbox is added.

## Start
Open CodeDium. F5 saves; F6 validates and previews in Terminal; F7 exports Desktop/code.app.pkg; F8 shows SDK help; F10 submits for explicit review. Copy samples/codedium-counter.fsh into the editor to try all three pages of GUI actions.

## Integer language
- let NAME VALUE: create or replace one integer variable.
- add/sub/mul/div/mod NAME VALUE: checked arithmetic on an existing variable.
- show VALUE: print integer.
- vars: print application-local variable names and values.
- resetvars: erase local variable state.
- repeat N ACTION: repeat a single arithmetic/let action 1–32 times. No nested repeats or shell commands.
- when A eq/ne/lt/le/gt/ge B ACTION: run one arithmetic/let/show action if the comparison is true.
- sdkhelp: built-in reference.

VALUE is a signed 32-bit integer or @NAME. NAME is lowercase ASCII, starts with a letter, and is at most 16 characters (letters, digits, underscore). A maximum of 16 variables per application is enforced. Arithmetic overflow, division by zero and missing variables stop that script action without a partial state change. A repeated action is atomic. State survives button clicks, not app relaunch or closing all windows. Preview is separate from app state.

New no-argument diagnostics: ver, version, lscpu, ssdinfo, vmdinfo, batteryinfo, hdainfo, audioinfo, netcards and lspci. These report existing FalconOS observations, not new physical driver support. Prior permitted commands remain available with their admitted arguments.

## GUI
Use #ui:title=, #ui:text= and up to 12 #ui:button=Label|command directives. Four buttons are shown per page. Prev/Next or arrow keys select actions; Enter executes the selected action. Existing four-button apps use the previous layout.

## Limits and publication
ASCII, 180-character command lines, and 4095 total package bytes remain deliberate limits of the current fixed SHFS and disk format. The builder now rejects packages that cannot be loaded. Old FAPP/1 apps remain compatible; apps using SDK 1.1 require Build 101 or later. Python host publisher and Cloudflare relay validation source are updated in this branch. The deployed relay and separate Marketplace review repository need coordinated updates before new commands can be published there. No production service deployment or public package submission was performed.

CI requires the actual C SDK regression and export tests, Python and JS validation tests, existing browser/media tests and strict QEMU ISO gates. Native interaction and screenshots are not certified by the host tests alone.
