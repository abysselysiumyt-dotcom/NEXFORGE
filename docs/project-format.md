# Project folders

A project is a folder with everything that belongs to one game:

```
My Game/
  project.nexforge     The project file
  scenes/              Scenes, see scene-format.md
  assets/              Models, pictures and sounds
```

`project.nexforge` is a UTF-8 text file in JSON:

```json
{
  "format": "nexforge-project",
  "version": 1,
  "name": "My Game",
  "start_scene": "scenes/main.nfscene"
}
```

All fields are needed, and unknown ones are errors.

## Paths inside a project

Files are named by their path from the project's folder, with `/` on every system. So a
project can be moved, renamed, shared through Git, and used on Windows and Linux.

A path cannot lead outside the project: `..`, drive letters and absolute paths are refused.
So are names that Windows does not allow, such as `a?b` or `con`. Names in all languages
work.

Windows and macOS usually treat `Level.nfscene` and `level.nfscene` as the same file, and
Linux does not. Avoid names that differ only in that.

Nothing personal is in the folder. Studio keeps the panel layout, the list of recent projects
and the recovery copies in the user's own settings folder.
