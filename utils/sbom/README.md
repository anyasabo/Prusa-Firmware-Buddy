# SBOM

`lib/sbom.yml` lists the third-party code of the firmware: the vendored libraries and
everything `utils/bootstrap.py` downloads. Each entry has the upstream version and commit,
the local changes, the license, and the identifiers (CPE, purl) that vulnerability scanners
match on.

| Tool | What it does |
| --- | --- |
| `check_sbom_manifest.py` | pre-commit hook: fails if a `.gitrepo` commit or a `bootstrap.py` version changes and the manifest does not |
| `gen_sbom.py` | writes a CycloneDX 1.6 SBOM of everything that ships: the firmware, the puppies, the Wi-Fi modules and the prebuilt binaries |

```sh
python utils/sbom/gen_sbom.py -o buddy.cdx.json   # needs pyyaml
grype sbom:buddy.cdx.json                                      # or any scanner that reads CycloneDX
```

## When you update a library

Update its entry in the same commit: `version`, `upstream_commit`, `subrepo_commit`, `cpe`,
`purl` and `patches`. The hook tells you if you forget. For a library without a `.gitrepo`
the hook can only check that the path exists.
