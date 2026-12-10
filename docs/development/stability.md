# Stability Guarantees

For people changing SIL Kit itself. The commitments to users are in
[Semantic Versioning](../for-developers/versioning.md). A change keeps these three surfaces stable:

| Surface | Lives in | Keep stable |
|---|---|---|
| Public API | The C-API in `SilKit/include/silkit/capi/`, and the header-only C++ hourglass over it in `SilKit/include/silkit/` | Deprecate before removing. Treat the C++ namespaces as public API too, although `versioning.md` promises nothing for them. The public headers compile at C++14: `Demos/`, `SilKitMonitor` and `SilKitSystemController` build at C++14 to keep that checked. |
| ABI | The exported C functions, implemented in `SilKit/source/capi/` | Nothing crossing the C-API changes layout or signature. |
| Wire format | `SilKit/source/wire/` and the serdes code of each service | Peers of different versions keep talking: the protocol version in the handshake and the capability negotiation cover the differences, and a peer that cannot is detected and dropped, never misread. The rules are in `SilKit/source/core/vasio/README-network-compatibility.md`. |

Experimental symbols (`SilKit_Experimental_*`, `Experimental` namespaces) may be removed without deprecation. An
experimental C function still never changes its signature incompatibly.
