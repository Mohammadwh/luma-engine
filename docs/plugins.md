# Luma panel widgets

Luma 0.2 supports declarative text widgets. Each plug-in is a single UTF-8 JSON file. Luma substitutes a small set of fields and treats the result as plain text. There is no code execution, command runner, network request, arbitrary QML loader or compositor plug-in loader in this format.

## Create a widget

Save the following file as `~/.config/luma/plugins/focus.json`. If you use a custom Luma configuration path, put the `plugins` directory next to that file.

```json
{
  "version": 1,
  "id": "focus",
  "name": "Focus",
  "description": "Show the active workspace and current layout.",
  "format": "WS {workspace} · {layout}"
}
```

Open the plug-in list in Studio and turn on **Focus**. Save a new format while Studio is open and check that the widget updates. Disable the widget before removing the file if you want the same ID to stay off after reinstallation.

## Fields

| Field | Rule |
| --- | --- |
| `version` | Numeric schema version 1 |
| `id` | File stem matching `[a-z][a-z0-9-]{0,47}` |
| `name` | Up to 48 UTF-16 code units |
| `description` | Up to 160 UTF-16 code units |
| `format` | Up to 80 UTF-16 code units, including placeholders |

All five keys are required. Unknown keys are rejected. Use nonempty, single-line plain text without leading or trailing whitespace, angle brackets or control characters. Reserve braces in the format for supported fields. Keep text short to fit a narrow panel.

| Placeholder | Meaning |
| --- | --- |
| `{workspace}` | Focused numeric workspace, or an en dash if unavailable |
| `{windows}` | Total window count across workspaces |
| `{monitors}` | Display count |
| `{layout}` | Current Luma layout |
| `{backend}` | Active data source or Preview |
| `{version}` | Luma application version |

Counts display an en dash in preview mode. The format does not expose window titles, application lists, files or environment variables.

## Discovery and recovery

The two built-ins, [Desk stats](../plugins/desk-stats.json) and [Layout label](../plugins/layout-label.json), ship in Qt resources. Their IDs are reserved. All widgets start disabled. New user manifests load automatically, including edits saved by replacing a file. Luma reads the first 32 visible local JSON files in filename order. Keep each under 8 KiB and use regular files. A broken file reports a diagnostic and drops only the affected local widget. Fix it and save to retry.

Luma remembers enabled IDs separately in `plugins-state.json` beside the main settings file. Changing a switch writes an atomic replacement under a lock. Removing the manifest hides the widget but retains the ID preference. A malformed state file disables all widgets and prevents changes to it until repaired. Save a copy and then replace its contents with the following to reset all widget preferences.

```json
{"version": 1, "enabled": []}
```

A state file can retain up to 128 unique IDs. Avoid symbolic links for the plug-in directory, manifest files and state file.
