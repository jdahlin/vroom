# The documentation website

[Zensical](https://zensical.org) makes it from `doc/`, as [`zensical.toml`](../../zensical.toml) says, and Read the Docs publishes `main`, as [`.readthedocs.yaml`](../../.readthedocs.yaml) says. `requirements.txt` has Zensical's version.

```bash
uvx --from zensical --with-requirements doc/manual/requirements.txt zensical serve
```

`zensical build --strict` writes `build/site/` and refuses a link to a page or heading that does not exist. CI runs it on every pull request that changes documentation, and nothing else when no source changes.

- **What is published** is a list in `zensical.toml`: `exclude_docs` leaves out the rest of `doc/`. A new page needs a line there and one in `nav`.
- **The text is not copied.** Documents of `doc/` are pages as they are. Some pages here only include a part of the top `README.md`, between its `--8<--` comments, and name it as `source:` so that "Edit on GitHub" opens it.
- **A link from a published document to one that is not** (a plan, mostly) is a full GitHub URL. So is every link in the shared parts of `README.md`.
- **Lists** need a blank line before them, and four spaces for a list in a list. GitHub accepts less.
- **The look** is `assets/vroom.css` and `theme/`, with the colors of the cartoon logo. `assets/logo.png` is a small copy of `doc/logos/hairpin-cartoon.png`.
