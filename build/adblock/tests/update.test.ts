import { expect, test } from "bun:test";
import { convert } from "../update";

test("keeps rules that block a whole domain", () => {
  expect(convert([
    "||ads.example^", "||x.ads.example^", "||path.example/ads/", "||popup.example^$popup",
    "||typed.example^$script", "||some.example^$domain=a.example", "##.ad", "! comment", "/banner/",
  ])).toEqual(["ads.example", "x.ads.example"]);
});

test("allows a third-party rule's domain on its own site", () => {
  const lines = ["@@w.site.example site.example", "w.site.example"];
  expect(convert(["||w.site.example^$third-party"])).toEqual(lines);
  expect(convert([], ["w.site.example"])).toEqual(lines);
});

test("keeps exceptions for blocked domains", () => {
  expect(convert([
    "||g.ads.example^",
    "@@||cdn.g.ads.example/x.js$script,domain=one.example|~two.example|three.*",
    "@@||ads.example/x$domain=one.example",
    "@@||g.ads.example/lib/", "@@||g.ads.example/y.js$script",
    // Not about a blocked domain, not requests to other sites, or patterns.
    "@@||other.example/x.js$domain=one.example", "@@||other.example/lib/",
    "@@||g.ads.example/click$popup", "@@||g.ads.example/own/$~third-party",
    "@@||g.ads.example/*/z.js", "@@||g.ads.example/w?$image",
  ])).toEqual([
    "@@ads.example one.example", "@@cdn.g.ads.example one.example",
    "@@g.ads.example/lib/", "@@g.ads.example/y.js", "g.ads.example",
  ]);
});
