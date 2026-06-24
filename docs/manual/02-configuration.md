# Chapter 2: Configuration File Reference

The EZDox configuration file is the heart of every documentation run. It
describes your project, points to source directories, selects markups and
targets, and can even define custom commands and pipelines.

## Supported Formats

EZDox accepts five config formats via SerdeTk:

| Extension | Parser used |
|-----------|-------------|
| `.yaml`   | YAML        |
| `.yam`    | YAML        |
| `.json`   | JSON        |
| `.sexp`   | S-Expression|
| `.xml`    | XML         |

You do not need to tell EZDox which parser to use; it detects the format
automatically from the file extension.

## Minimal Example

```yaml
project: "MyProject"
version: "1.0.0"
sources:
  - src
includes:
  - include
excludes:
  - build
targets:
  - HTML
markups:
  - Markdown
```

Save the file as `EZDox.yaml` in your project root. EZDox will find it
automatically when you run `ezdox-cli generate` without an explicit `-C` flag.

## Field Reference

- `project` (string): Human-readable project name used in titles and headers.
- `version` (string): Version string displayed next to the project name.
- `sources` (list of paths): Directories to scan for documented source files.
- `includes` (list of paths): Additional include directories for context.
- `excludes` (list of paths): Patterns or directories to skip during scanning.
- `targets` (list of strings): Output formats to render. Built-ins are HTML,
  LaTeX, Manpage, ROFF, and XML.
- `markups` (list of strings): Text formats to apply to doc comments. Built-ins
  are Markdown, ReStructuredText, Docbook, and XWiki.

## Commands and Pipelines

You can define shell commands inside the config:

```yaml
commands:
  build: "ezdox-cli generate -C EZDox.yaml -O build/docs"
  publish: "rsync -avz build/docs/ docs.example.com:/var/www/docs"

pipelines:
  release:
    - build
    - publish
```

Run a command with `ezdox-cli run -C EZDox.yaml -n build`. Run a pipeline with
`ezdox-cli run -C EZDox.yaml -n release`. Commands support environment
injection, working directory overrides, and timeouts.

## Environment Variables

The config file can reference environment variables that EZDox injects into
command execution:

```yaml
environment:
  EZDOX_COLOR: "auto"
  EZDOX_JOBS: "4"
```

These values are exported before each command in a pipeline. You can override
them on the CLI with `-e KEY=VALUE` or `--env KEY=VALUE`.

## Validation

Use `ezdox-cli config validate` to check your config for structural errors:

```bash
ezdox-cli config validate -C EZDox.yaml
```

If the file is malformed or references unknown targets, the command exits with
code 2 and prints a list of errors.

## Tips

- Keep `excludes` strict to avoid scanning generated code or third-party headers.
- Use `includes` only when your source files rely on external headers for
  macro definitions that affect Doxygen parsing.
- Store sensitive values in environment variables rather than the config file.
