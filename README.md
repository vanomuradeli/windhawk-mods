# Windhawk Mods

A collection of custom mods for [Windhawk](https://windhawk.net/) by Ivan Holik.

## Mods

### [Explorer Tree Nested Indent](mods/explorer-tree-nested-indent.wh.cpp)

Customizes the horizontal indentation width of nested folders in the Windows File Explorer navigation pane and standard Open/Save file dialogs (`NamespaceTreeControl`), with optional vertical guide lines for each ancestor level.

![Explorer Tree Nested Indent Demo](assets/explorer-tree-nested-indent/Demo.gif)

**Features:**
- Configurable horizontal offset per nesting level measured in space characters of the current folder tree font (`4`–`20`, default: `12`).
- Optional vertical guide lines aligned to each visible ancestor level.
- Automatic guide line color adaptation for light and dark themes.
- Full DPI scaling support and accurate mouse hit-testing for adjusted item positions.

**Settings:**
- **Indent width (spaces):** Horizontal offset per nesting level (`4`–`20`, default: `12`).
- **Show vertical indent lines:** Toggle vertical guide lines (`true` / `false`, default: `true`).

## Installation

1. **From the Windhawk Catalog (once published):**
   Open Windhawk, search for the mod name (e.g., **Explorer Tree Nested Indent**), and click **Install**.
2. **Manual Installation:**
   1. Open Windhawk and click **Create a new mod** in the bottom-right corner.
   2. Open the desired `.wh.cpp` file from the [`mods/`](mods) directory and copy its entire contents.
   3. Replace the default template code in the Windhawk editor with the copied code.
   4. Click **Compile mod**, then **Exit editing mode**.

## License

This repository is licensed under the [MIT License](LICENSE).