# Project folders

A project is a folder with everything that belongs to one game:

```
My Game/
  project.nexforge     The project file
  scenes/              Scenes, see scene-format.md
  assets/              Models and pictures
  materials/           Materials made of nodes, see material-format.md
  effects/             Particle effects of your own, see scene-format.md
```

Files can also be anywhere else in the project. Studio moves deleted ones into the hidden folder
`.trash`, from where they can be taken back. Empty it yourself from time to time, and leave it out of
Git.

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

## IDs of imported files

The first time that a scene uses a model, a picture, a material or an effect such as `rock.glb`, NEXFORGE writes `rock.glb.nfasset` next to it:

```json
{
  "format": "nexforge-asset",
  "version": 1,
  "id": "d3b2e655ae588e56f1fd5f8fd04215c1",
  "size": 120484,
  "hash": "ca1bca34ed7ef291"
}
```

Scenes refer to the ID, so the model can be moved and renamed. Move both files together, or
only the model: then it is recognised by its size and contents (64-bit FNV-1a). **Share the
`.nfasset` files along with the models**, for example through Git. Without them, scenes do
not find their models.

If a model is copied together with its record, the copy gets an ID of its own.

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
