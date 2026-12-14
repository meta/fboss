# Device Access (Meta External)

How to execute commands, upload files, and download files on the test switch.

## Prerequisites

Use authorized SSH access to your reserved test switch. Stop if access is denied. Verify with:

```bash
ssh <user>@<switch> "hostname"
```

> **Customization point**: If your environment uses a different device
> access method (e.g., an MCP server, console server, or lab management
> API), create `facebook/device-access.md` in this skill directory with
> your method. The skill will automatically prefer it over this file.

## Commands

### Run a command on the switch

```bash
ssh <user>@<switch> "<command>"
```

### Run a long-running command

Keep the SSH command attached through completion, or use your lab's
managed test runner for a background job. Read the log through the
session or runner that started the test.

### Upload a file to the switch

```bash
scp <local_path> <user>@<switch>:<remote_path>
```

### Download a file from the switch

```bash
scp <user>@<switch>:<remote_path> <local_path>
```
