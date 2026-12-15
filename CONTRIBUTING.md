# Contributing

Ideas and in-game testing are welcome alongside code changes. For an animation suggestion, describe the in-game situation and what you would like the movement to look like. A short clip or a sketch can help.

For a bug report, include the mod, DF and DFHack versions, operating system, other graphics mods, and steps to reproduce. For renderer problems, include the relevant `dwarf-actions status` or `dwarf-walking status` output from the affected fortress. See the [status-collection walkthrough](README.md#collecting-renderer-status-for-a-bug-report) for console and in-game steps.

For code changes, use the build commands in the README and describe what you tested in the pull request. A shared renderer change should exercise both profiles. Explain any behavior change in Actions or Walking and whether you tested it in a fortress.

`dwarf-actions/` contains the Actions gameplay bridge and appearance capture. `dwarf-step/` contains the Walking gameplay bridge. `dwarf-render-core/` contains the shared native renderer and its test fixtures.
