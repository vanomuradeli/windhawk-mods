# Windhawk Mods

A collection of custom mods for [Windhawk](https://windhawk.net/) by Ivan Holik.

## Mods

### [Explorer Tree Nested Indent](mods/explorer-tree-nested-indent.wh.cpp)

Customizes the horizontal indentation width of nested folders in the Windows File Explorer navigation pane and standard Open/Save file dialogs (`NamespaceTreeControl`), with optional vertical guide lines for each ancestor level.

![Explorer Tree Nested Indent Demo](assets/explorer-tree-nested-indent/Demo.gif)

**Features:**
- Optional horizontal offset per nesting level measured in space characters of the current folder tree font (`4`–`20`, default: `7`), which can be toggled independently of guide lines.
- Optional vertical guide lines aligned to each visible ancestor level.
- Automatic guide line color adaptation based on the active background color (light, dark, and custom themes).
- Full DPI scaling support and accurate mouse hit-testing for adjusted item positions.

**Settings:**
- **Show vertical indent lines:** Draw vertical guide lines for nested folder levels (`true` / `false`, default: `true`).
- **Custom indent width:** Override the default horizontal indent width per nesting level (`true` / `false`, default: `true`).
- **Indent width (spaces):** Horizontal offset per nesting level measured in space characters of the folder tree font (`4`–`20`, default: `7`).

## Installation

1. Open Windhawk and go to the **Explore** tab.
2. Find **Explorer Tree Nested Indent** and click **Details**.
3. Click **Install**.

## License

This repository is licensed under the [MIT License](LICENSE).