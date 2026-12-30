# The documentation website

An [mdBook](https://rust-lang.github.io/mdBook/) site. Read the Docs builds it from `main` as [`.readthedocs.yaml`](../../.readthedocs.yaml) says.

```bash
mdbook serve doc/site
```

The result is in `build/site/`.

- **The text is not copied.** Most pages in `src/` only include a file of `doc/`, or a part of the top `README.md` between `ANCHOR` comments. Change the text there.
- **A new page** is a file in `src/` and a line in `src/SUMMARY.md`. One that includes `doc/NAME.md` has the same name, so that links between the documents work.
- **A link to a document that is not on the site** (a plan, mostly) needs a line under `[output.html.redirect]` in `book.toml`, which sends it to GitHub.
- **mdBook's version** and its checksum are in `.readthedocs.yaml`.
- **The look** is `theme/vroom.css`, over mdBook's own theme, with the colors of the cartoon logo. `src/logo.png` is a small copy of `doc/logos/hairpin-cartoon.png`.
