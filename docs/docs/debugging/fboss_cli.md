---
sidebar_position: 1
---

# FBOSS2 CLI

The FBOSS2 CLI (`fboss2`) is a command-line tool for interacting with and managing FBOSS switches. It provides comprehensive visibility into the switch's operational state, configuration, and various subsystems.

There are two flavors of the binary:

- **fboss2**: Provides the ability to inspect the state of the switch through `show`, `clear`, and other operational commands.
- **fboss2-dev**: Includes everything in `fboss2` plus `config` (and related `delete`) subcommands for managing the switch configuration locally. These configuration commands are kept in a separate binary to give operators more control over how they choose to introduce and manage configuration changes on the switch; this may change in the future. See [fboss2-dev config commands](./fboss2_dev_config.mdx).

## Overview

FBOSS2 CLI is the primary tool for:
- **Monitoring**: View real-time switch state, port status, and traffic statistics
- **Troubleshooting**: Debug connectivity issues, inspect routing tables, and analyze network behavior
- **Configuration**: Modify switch settings, manage interfaces, and apply policies (`fboss2-dev`)
- **Operational tasks**: Verify configurations, check hardware health, and validate deployments

### Basic Usage

```bash
# General syntax
fboss2 <command> [subcommand] [options]

# Get help
fboss2 --help
fboss2 <command> --help
```

---

## Command Overview

The FBOSS2 CLI organizes functionality into the following top-level commands:

| Command | Description |
|---------|-------------|
| `show` | Display current state, statistics, and configuration information |
| `clear` | Reset counters, clear tables, and remove temporary state |
| `set` | Modify object properties and settings |
| `get` | Retrieve specific object information |
| `config` | Configuration management commands (`fboss2-dev` only) |
| `create` | Create new objects (routes, ACLs, etc.) |
| `delete` | Remove objects from the switch |
| `bounce` | Disable and re-enable objects (ports, interfaces) |
| `reload` | Reload configuration or state for objects |
| `debug` | Access debugging and diagnostic functions |
| `start` | Start events or processes |
| `stop` | Stop events or processes |
| `stream` | Continuously stream real-time data |
| `help` | Display help information for commands and objects |

### Command Syntax Pattern

Most commands follow a consistent pattern:

```bash
fboss2 <verb> <object> [options]
```

For example:
```bash
fboss2 show port              # Display port information
fboss2 clear arp              # Clear ARP table
fboss2 set port eth1/1/1 ...  # Modify port settings
fboss2 bounce port eth1/1/1   # Bounce a port
```

---

## Command reference

- [fboss2 commands](./fboss2_commands.mdx): every `show`, `clear`, `set` and other operational command, grouped by area, with usage, descriptions and sample output.
- [fboss2-dev config commands](./fboss2_dev_config.mdx): the session-based configuration workflow and every `config` and `delete` command.

---

## help

Display help information for commands and objects.

**Usage:**
```bash
fboss2 help
fboss2 help <command>
fboss2 <command> --help
```
---

## See Also

- [fboss2 commands](./fboss2_commands.mdx)
- [fboss2-dev config commands](./fboss2_dev_config.mdx)
- [CLIs for L1 Debugging](/docs/debugging/clis_for_l1_debugging.md)
