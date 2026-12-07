# FMI headers

The official C headers of the Functional Mock-up Interface, vendored (not a submodule) because the `fmi-standard`
repository is large and holds the headers of each FMI version on a different tag.

| Folder | Files | Source | License |
|---|---|---|---|
| `2.0/` | `fmi2Functions.h`, `fmi2FunctionTypes.h`, `fmi2TypesPlatform.h` | `headers/` of [modelica/fmi-standard](https://github.com/modelica/fmi-standard), tag [v2.0.5](https://github.com/modelica/fmi-standard/tree/v2.0.5/headers) | BSD-2-Clause (`LICENSE.txt` of the same tag, copied to `licenses/fmi-standard.txt`) |

The files are copied unchanged, including their CRLF line endings (`.gitattributes` excludes this folder from line
ending normalization). Their git blob hashes equal those of the tag, which can be checked with:

```bash
git hash-object --no-filters 2.0/*.h
curl -s "https://api.github.com/repos/modelica/fmi-standard/git/trees/v2.0.5?recursive=1" | grep -A1 '"headers/fmi2'
```

The FMI 3.0 headers will be added to `3.0/` when Vecosim supports FMI 3.0 (CS-04, CS-05).
