# Third-party notices

## Delectatio et Dominium

The files below are modified copies of files from Delectatio et Dominium's cum module (regalrascal.cum):

- `dist/SKSE/Plugins/SkyrimNet/external/community.snsextras/triggers/sdb_cum_ambient_narr.yaml`
- `dist/SKSE/Plugins/SkyrimNet/external/community.snsextras/prompts/submodules/user_final_instructions/0520_ded_cum_disposition.prompt`
- `dist/SKSE/Plugins/SkyrimNet/external/community.snsextras/prompts/submodules/character_bio/0175_ded_cum.prompt`

```
MIT License

Copyright (c) 2026 The Delectatio et Dominium project contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## SkyrimNet plugin API headers

`include/skyrimnet/PublicAPI.h`, `PublicAPIDiaryQuery.h` and `PublicAPIMemoryQuery.h` are SkyrimNet's plugin API
headers, MIT licensed by Fateless.Ai; see `include/skyrimnet/LICENSE-SkyrimNet-API.txt`.

## CommonLibSSE-NG

Built from MinLL/CommonLibVR (MIT) through the pinned overlay port in `ports/commonlibsse-ng`.

## SeverActions and M.A.R.A.S

`community.snsextras` also replaces `0250_severactions_fertility.prompt` (SeverActions) and
`maras_relations/0010_pregnancy.prompt`, `character_bio/0602_maras_relations.prompt` and
`triggers/ttm_pregnancy_announced.yaml` (M.A.R.A.S) with files written from scratch. They use these mods' data
(decorator names and fields, event fields) and contain none of their text; the 0602 replacement keeps M.A.R.A.S's
render-mode conditions so it renders in the same prompts.
For interoperability, `src/Fertility.cpp` lists the field names of M.A.R.A.S's `ttm_event` event type, and its own
short description string, so the event type can be given back to M.A.R.A.S unchanged when the announcement is no
longer held back.

## OmniSight OStim scene prompt

`prompts/submodules/omnisight_scene/0105_ostim_scene.prompt` is based on Severause's Omnisight_Ostim prompt.
