# Diagram sources

These are the Mermaid sources of the diagrams in [../ARCHITECTURE.md](../ARCHITECTURE.md).
The report embeds pre-rendered PNGs from `docs/images/`, so it displays in any
Markdown viewer.

After editing a `.mmd` file, re-render its image with the Mermaid CLI:

```sh
npx -p @mermaid-js/mermaid-cli@11.4.2 mmdc -i docs/diagrams/07-auto-bpm-pipeline.mmd -o docs/images/07-auto-bpm-pipeline.png -s 2 -b white
```
