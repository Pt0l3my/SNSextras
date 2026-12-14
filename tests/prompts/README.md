# Prompt render tests

`test_prompts.py` renders every SNSextras prompt and trigger template in many situations and checks what comes out:
- who learns about a cum mark;
- OmniSight scene text;
- each pregnancy stage, for the woman herself, her partner, the father and everyone else;
- every setting;
- no OStimNet, DeD, FMR or M.A.R.A.S installed.

`render.cpp` renders one template with [Inja](https://github.com/pantor/inja), the engine SkyrimNet's templates are
based on. It mocks the SkyrimNet, OStimNet, DeD, SNSextras and M.A.R.A.S functions the templates call. Two SkyrimNet
behaviours are matched: `{% elif %}` is accepted, and `## ` headings are text, not line statements.

```
g++ -std=c++17 -I INJA/single_include -I INJA/third_party/include tests/prompts/render.cpp -o render
python3 -I tests/prompts/test_prompts.py ./render
```

`INJA` is a checkout of Inja (header-only; its `third_party/include` holds nlohmann/json). The tests need Python 3.9 or
later with PyYAML. Every case runs twice, with and without Inja's block trimming, so whitespace never decides an
outcome.
