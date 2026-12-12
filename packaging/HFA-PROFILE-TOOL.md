# HFA Profile Tool

`hfa_profile_tool.py` is a read-only profile diagnostic utility except for the explicit
`import`, `export`, and `migrate-overrides` output paths. It never edits NIF, TRI, ESP/ESL,
saves, or the active MO2 profile.

Requirements:

- Python 3.11 or newer.
- The workspace copy of `adeptive-pantyhose-fit` is only required for `classify`.

## Validate profiles

```powershell
python .\hfa_profile_tool.py check --path .\profiles
```

## Export the frozen Cos baseline as a v2 profile

```powershell
python .\hfa_profile_tool.py export-cos `
  --baseline .\baseline.json `
  --output .\profiles\cos-caenarvon.json
```

## Import or export a validated profile

```powershell
python .\hfa_profile_tool.py import `
  --source .\my-profile.json `
  --destination-dir .\profiles

python .\hfa_profile_tool.py export `
  --profile .\profiles\cos-caenarvon.json `
  --output .\cos-export.json
```

## Dry-run shoe resolution

```powershell
python .\hfa_profile_tool.py resolve `
  --profile .\profiles\cos-caenarvon.json `
  --key "[Caenarvon] Cosplay Pack.esp|000E54"
```

## Migrate overrides

```powershell
python .\hfa_profile_tool.py migrate-overrides `
  --input .\overrides-v1.json `
  --output .\overrides-v2.json
```

The command preserves the source through a `.v1.json` backup and writes a
`.migration.json` report. It does not overwrite an existing output unless `--force` is
explicitly supplied. A record with a valid `profileId` keeps that ownership. A record
without a valid profile is preserved with `legacy=true` and `legacyReason`; the runtime
does not apply it to any profile until the value is recalibrated and saved under the
current profile.

## Inspect shoe geometry without guessing

```powershell
python .\hfa_profile_tool.py classify --nif "C:\path\to\shoe_1.nif"
```

The classifier reports structural evidence only. If a usable `Feet` shape and shell are
present, the result still requires height calibration; if they are absent, the result is
`unsupported`. It never assigns a guessed `heelElevation`.

## Build a verified shoe morph index

```powershell
python .\hfa_profile_tool.py build-shoe-morph-index `
  --baseline ..\baseline.json `
  --evidence ..\asset-evidence.json `
  --output ..\asset-morph-index.json
```

The command verifies current winner files, resolves shoe TRI paths through the offline
Workbench entry, parses every TRI, and records shape/morph names. It does not edit NIF or
TRI files.

## Check profile morph collisions

```powershell
python .\hfa_profile_tool.py collision `
  --index .\asset-morph-index.json `
  --baseline .\baseline.json `
  --profile .\profiles\cos-caenarvon.json
```

`risk=high` means a reachable shoe asset has the same morph name and the profile writes a
non-zero value. `medium` means the shared name exists but the checked endpoint writes zero
or no shoe rule reaches it. `intentional` remains `null` until the profile author confirms
the shared deformation is desired.

The collision report is diagnostic. It does not by itself authorize a profile to write at
runtime.

## Build the runtime verification index

```powershell
python .\hfa_profile_tool.py build-profile-verification `
  --evidence .\profile-verification-source.json `
  --workspace . `
  --output .\profile-verification.json
```

The builder validates every profile, binds its exact SHA256, requires evidence for every
declared channel, and copies explicit target/shoe/body impact evidence into the index.
The runtime only auto-applies a profile whose index entry is `verified` and whose current
file hash matches. `ambiguous`, `unsupported`, and `high_risk` entries remain diagnostic.

`NoHeel` is not a required name. Valid channel names are supplied by the profile and its
asset evidence. A missing `NoHeel` is not an error when all required `Heel`, `HighHeel`, or
multi-channel targets are present and direction is verified.
