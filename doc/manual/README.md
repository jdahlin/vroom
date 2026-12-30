# The documentation website

[Zensical](https://zensical.org) builds the site from `doc/`, and Read the Docs publishes it from `main`. [STYLE-docs.md](../STYLE-docs.md) says how to write a page.

To see your changes as you make them, run this from the top of the repository and open the address it prints:

```bash
uvx --from zensical --with-requirements doc/manual/requirements.txt zensical serve
```

CI builds the site with `zensical build --strict`, which refuses a link to a page or heading that doesn't exist, and checks the text with Vale.

## Add a page

Add the page to `nav` in [`zensical.toml`](../../zensical.toml). Everything in `doc/manual/` is published; a page elsewhere in `doc/` also needs a line in `exclude_docs`, which is a list of what to let through.

An option gets a page in `options/` and a link from `options.md`. A warning gets one in `warnings/` and a row in `warnings.md`.

If a published page links to a document that isn't published, such as a plan, use the full GitHub URL.

## Add a diagram

The diagrams are SVG files in `diagrams/`, and `assets/diagrams.css` has their colors. Include one in the page itself, with a blank line before and after:

```html
<figure class="vd-figure">
--8<-- "doc/manual/diagrams/stack-protector.svg"
</figure>
```

An image link such as `![](...)` doesn't work, because the drawing can't follow the switch between light and dark then. GitHub's own view of the page doesn't show the drawing, so the text has to make sense without it.

## Text from the top README

A few pages still include a part of the top `README.md`, marked there with `--8<--` comments. They name it as `source:`, so that "Edit on GitHub" opens the right file. New pages don't do this: a project's front page and its manual have different readers.

## Markdown that only GitHub accepts

Zensical is stricter than GitHub about lists. Put a blank line before a list, and indent a nested list by four spaces.

## The look

The colors come from the logo and are set in `assets/vroom.css`. `assets/logo.png` is a small copy of `doc/logos/hairpin-cartoon.png`.
