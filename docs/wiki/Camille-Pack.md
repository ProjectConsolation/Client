# Camille Pack (DLC1)

The Camille Pack is the console DLC with four maps: **Bags**, **Canals**, **Cistern** and **Dam**. We are porting it to PC. It is still in development, and the maps are **not included** in the nightlies.

When the maps are installed, they appear in the map list, and the `Camille Moshpit` playlist plays all of them. Without them, that playlist is hidden. The [Fastfile Devlog](https://github.com/ProjectConsolation/Client/wiki/Fastfile-Devlog) shows the progress.

## Technical Details

The Xbox pack contains Bags, Canals, Cistern, and Dam, four matching load zones,
and eight localized content zones. `mappack1.id` is intentionally ignored.

`tools/xenon-converter/audit_dlc.py` validates the source-zone inventory.
`stage_camille_pack.py` stages converted PC map probes and load zones, an
IWI-only `consolation/main/csl_dlc01.iwd`, and a conversion report. It refuses
existing destinations and never installs files automatically. Do not overwrite
a working Canals installation with an unverified staging copy.

Global image names with different pixels across maps are omitted from the IWD
and reported rather than resolved by load order. Zone-local generated lightmaps
and reflection probes stay inside their zones. The archive covers validated
inline DXT images, not every possible image type or external dependency.

`mp_bags`, `mp_canals`, `mp_cistern` and `mp_dam` no longer automatically preload
`common_xenon`, including when their `_load` zones are requested. Their map
packages must supply their required assets; disabling the old donor does not
create missing render/audio data. DLC image archive scoping and the required
shared `common_consolation` HUD zone are unchanged. No installed donor file is
deleted by this source change. Rebuild the client to apply the loading policy.

Maps can package native audio in their own fastfile or an adjacent
`<map>_audio.ff` asset-only companion. The
companion loads before its map in the same native batch and shares map ownership;
adding another custom map does not require a new C++ name check. Shipment does
not gain access to DLC image archives through this audio dependency.

The `csl_dlc01.iwd` archive is currently mounted for the filesystem session.
Its image overrides are restricted to DLC zones during image loading. Physical
archive unmount/close on a stock-map switch is not implemented: it must preserve
native searchpath ownership and any outstanding stream/DB file handles.

QoS PC's native arena loader requests the `mp/jbmaps.arena` rawfile from the
asset database. The client appends the loose `consolation/mp/csl_dlc01.arena`
to that stock rawfile and leaves parsing, map table creation, and the 64-entry
capacity checks to QoS. This preserves the stock map list. The companion list
does not itself load map zones, emulate DLC entitlement, or provide translations.

Remaining work includes localized content conversion, non-emitted asset types,
unresolved references and material substitutions, image coverage, and runtime
tests of loading, spawning, shooting, unloading, and map changes for every map.
