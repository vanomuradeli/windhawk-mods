# Windhawk Mods

A collection of custom mods for [Windhawk](https://windhawk.net/) by Ivan Holik.

## Mods

### [Explorer Tree Nested Indent](mods/explorer-tree-nested-indent.wh.cpp)

Customizes the horizontal indentation width of nested folders in the Windows File Explorer navigation pane and standard Open/Save file dialogs (`NamespaceTreeControl`), with optional vertical guide lines for each ancestor level.

![Explorer Tree Nested Indent Demo](assets/explorer-tree-nested-indent/demo-1-6-0.gif)

**Features:**
- Optional horizontal offset per nesting level measured in space characters of the current folder tree font (`4`–`20`, default: `7`), which can be toggled independently of guide lines.
- Optional vertical guide lines aligned to each visible ancestor level.
- Automatic guide line color adaptation based on the active background color (light, dark, and custom themes), or a fixed custom color. <!-- изменено -->
- Compatibility with translucent window styles (such as *Windows 11 File Explorer Styler* with the entire-window effect). <!-- добавлено -->
- Full DPI scaling support and accurate mouse hit-testing for adjusted item positions.

**Settings:**
- **Show vertical indent lines:** Draws subtle vertical guide lines for
  nested folder levels (default: `true`).
- **Custom line color:** Use a fixed custom color for the guide lines
  instead of auto-adapting to the current theme (default: `false`).
- **Line color:** Color of the vertical guide lines when **Custom line
  color** is enabled (default: `#D6D6D6`).
- **Custom indent width:** Enables overriding the default horizontal indent
  width per nesting level (default: `true`).
- **Indent width (spaces):** Horizontal offset per nesting level measured in
  space characters of the folder tree font (`4`–`20`, default: `7`). Applies
  when **Custom indent width** is enabled.

## Installation

1. Open Windhawk and go to the **Explore** tab.
2. Find **Explorer Tree Nested Indent** and click **Details**.
3. Click **Install**.

## License

This repository is licensed under the [MIT License](LICENSE).