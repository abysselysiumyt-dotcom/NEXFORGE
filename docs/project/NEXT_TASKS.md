# Next tasks

## Only the founder can do these

1. Use Studio on a real PC, and record the GPU (`check_gpu.bat` or
   `nexforge_shapes --list-gpus`) in [BUILD_STATUS.md](BUILD_STATUS.md).
2. Create the GitHub repository, push, and check that CI passes. The Visual Studio
   build has never been run.
3. Deal with the "Founder decisions" in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

Two acceptance tests need people. Somebody who has never seen NEXFORGE builds a scene of ten
objects, saves it and opens it again, without help (step 4), and arranges it without typing a
number (step 5). Note where they hesitate.

## Next: Foundation 0.1, step 6 (projects)

A project is a folder with everything that belongs to a game. Each item is one pull request.

1. **Project format.** A `project.nexforge` text file with a format version, a name and the
   scene to open first; `scenes/` and `assets/` folders. Record it as ADR-0020.
   *Test:* round trip; damaged files give errors that say where.
2. **Paths inside a project** are relative and use `/`, so that a project can be moved,
   shared through Git and used on Windows and Linux. They cannot point outside.
   *Test:* moving the folder; names in Hindi; `..` is refused.
3. **Start screen:** new project, open project, recent projects.
4. **Asset browser panel** that shows the project's files, creates folders and scenes, and
   opens scenes by double-click.
5. **Recovery after a crash.** Save unsaved scenes aside every few minutes, and offer them at
   the next start.
   *Test:* killing Studio loses at most that time.
6. **Settings of Studio** in one file: recent projects, layout, interface scale.

Step 6 is done when a project made on Windows opens unchanged on Linux, and the other way
round.

Then comes step 7: importing models, textures, materials and lights.
