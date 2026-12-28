# Contributing to NEXFORGE

Thank you for helping. You do not need a powerful computer or any paid software.
Without a GPU, a software Vulkan driver is enough (see
[docs/building.md](docs/building.md)).

## Finding something to do

- New here: [docs/project/STARTER_ISSUES.md](docs/project/STARTER_ISSUES.md)
- What comes next: [docs/project/NEXT_TASKS.md](docs/project/NEXT_TASKS.md)
- The larger plan: [docs/roadmap.md](docs/roadmap.md)

For anything larger than a small fix, open an issue before you write code.
Milestones are built in order, so a good feature can still be too early.

## Making a change

1. Fork the repository and create a branch.
2. Make the change, with a test for new behaviour.
3. Run `cmake --build --preset debug` and `ctest --preset debug`.
4. Run `clang-format -i` (version 18) on the files you changed.
5. Open a pull request that says what changed, why, and how you tested it.

## Rules for code

- **Finish what you add.** No stubs that pretend to work. A smaller complete
  change is better than a larger unfinished one.
- **Return errors, do not throw them.** Failures that a correct program can meet
  use `nf::Result`. Use `NF_VERIFY` only for programming mistakes.
- **Respect the layers.** `tools/check_architecture.py` enforces them, and
  [docs/architecture.md](docs/architecture.md) explains them.
- **Vulkan validation must stay silent.** The GPU tests fail on any validation
  error or warning.
- **Comments say why,** not what the next line does.
- **Measure before optimising,** and put the numbers in the pull request.

## Dependencies

Every dependency costs build time and future maintenance. Propose it in an issue
first. It must be free, have a licence compatible with Apache 2.0, be pinned to
one commit and hash, and be reachable only through an interface NEXFORGE owns.
Record it in [third_party/DEPENDENCIES.md](third_party/DEPENDENCIES.md).

## Licence of contributions

Contributions are accepted under the Apache License 2.0, as section 5 of the
[LICENSE](LICENSE) describes. Only submit work that you have the right to submit.
If a tool generated part of it, you are still responsible for reviewing it, testing
it and making sure that it may be used.

Everyone taking part follows the [Code of Conduct](CODE_OF_CONDUCT.md).
