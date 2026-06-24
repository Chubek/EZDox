# Chapter 3: CLI Usage Guide

The EZDox command-line interface is organized around subcommands. Each
subcommand corresponds to a major workflow: generating docs, managing bundles,
inspecting configs, or scanning sources for Doxygen commands.

## Global Options

These options are accepted before any subcommand:

```bash
ezdox-cli -C EZDox.yaml -H ~/.ezdox --color always --verbose
```

- `-C, --config <path>`: Path to the EZDox config file.
- `-H, --home <path>`: Override `$EZDOX_HOME` (default `~/.ezdox`).
- `--color <auto|always|never>`: Control colored output.
- `-v, --verbose`: Increase verbosity; repeat for more detail.
- `-q, --quiet`: Suppress non-error output.

## Subcommands Overview

| Command   | Purpose                                      |
|-----------|----------------------------------------------|
| `help`    | Show usage information                       |
| `version` | Print version and build flags                |
| `paths`   | Print resolved EZDox directories             |
| `config`  | Scaffold, validate, print, or run config   |
| `bundle`  | Build, install, list, remove, inspect bundles|
| `find`    | Scan sources for doc comments and commands   |
| `generate`| Render documentation from config and sources |
| `install` | Install generated docs to a destination      |
| `run`     | Execute a named command or pipeline          |
| `doctor`  | Diagnose environment and config health       |

## Config Subcommands

### Scaffold

```bash
ezdox-cli config scaffold -f yaml -o EZDox.yaml \
  -p "MyProject" -V "1.0.0" -m Markdown -t HTML -S src
```

### Validate

```bash
ezdox-cli config validate -C EZDox.yaml
```

### Print

```bash
ezdox-cli config print -C EZDox.yaml --key project
```

### Run

```bash
ezdox-cli config run -C EZDox.yaml -n build --dry-run
```

## Bundle Subcommands

Bundles let you distribute custom markups and targets. The workflow is:

```bash
ezdox-cli bundle build -s extensions/my-bundle -o dist/my-bundle.ezb \
  -n my-bundle -V 0.1.0 -d "My custom bundle"

ezdox-cli bundle install -b dist/my-bundle.ezb --force

ezdox-cli bundle list --long

ezdox-cli bundle inspect -b dist/my-bundle.ezb --json

ezdox-cli bundle remove -n my-bundle -y
```

## Find Subcommands

The `find` command scans source files for Doxygen-style comments:

```bash
ezdox-cli find -S src -g "**/*.cpp" -c "@param" --summary
```

Use `--json` to emit machine-readable output for integration with CI systems.

## Generate Subcommands

The `generate` command is the main documentation renderer:

```bash
ezdox-cli generate -C EZDox.yaml -O build/docs -t HTML -m Markdown --clean
```

Add `--profile` to print the number of doc items discovered after generation.

## Environment Variables

| Variable         | Default       | Purpose                          |
|------------------|---------------|----------------------------------|
| `EZDOX_HOME`     | `~/.ezdox`    | Root for bundles, cache, etc.    |
| `EZDOX_CONFIG`   | `EZDox.yaml`  | Default config file name         |
| `EZDOX_COLOR`    | `auto`        | Color output mode                |
| `EZDOX_JOBS`     | `auto`        | Parallelism for generation       |

## Exit Codes

| Code | Meaning            |
|------|--------------------|
| 0    | Success            |
| 1    | General failure    |
| 2    | Config error       |
| 3    | Invalid arguments  |
| 4    | Not found          |
| 5    | Dependency missing |
