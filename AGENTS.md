# Instructions for AI coding sessions

At the start of a session, read these before changing anything:

1. `docs/project/PROJECT_STATUS.md`: what exists.
2. `docs/project/NEXT_TASKS.md`: the next precise task.
3. `docs/project/TECHNICAL_DECISIONS.md`: what is decided and why.
4. `docs/project/BUILD_STATUS.md`: what was built and tested, and where.
5. `docs/project/KNOWN_ISSUES.md`.

Do not trust a status file over the code. Build and run the tests first.

Rules:

- Follow `CONTRIBUTING.md`. Build milestones in the order of `docs/roadmap.md`.
- Never claim that something works without having run it. Say what was not tested.
- Never add a stub that pretends to work.
- Set `NEXFORGE_TEST_NO_SKIP=1` when testing, so that a skipped GPU test cannot
  pass for a successful one.
- Locked decisions (C++20, CMake, Vulkan first, Dear ImGui for early tools, Jolt
  behind an adapter, glTF, SQLite) change only with the founder's agreement.
- Nothing may need paid services. Ask before anything that costs money, is slow or
  destroys work.

At the end of a session, update the five files above and `CHANGELOG.md`, then
commit.
