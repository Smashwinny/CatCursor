import math
import unittest
import cairo
from motion import Motion, paint


class TestMotion(unittest.TestCase):
    def setUp(self):
        self.vm = Motion()
        self.now = 1000

    def frame(self, action="", coat="black", x=500):
        self.now += 20
        state, pet, ball = self.vm.frame(self.now, .02, x, 400, 1280, 800,
                                         coat, 1, action, 0, 48)
        for layer in (pet, ball):
            self.assertEqual(len(layer), layer[0])
            self.assertTrue(all(map(math.isfinite, layer)))
            if len(layer) > 5:
                image = cairo.ImageSurface(cairo.FORMAT_ARGB32, 300, 300)
                paint(cairo.Context(image), layer)
                self.assertTrue(any(image.get_data()))
        return state, len(ball) > 5

    def test_interaction(self):
        self.assertEqual(self.frame(), ("idle", False))
        self.assertEqual(self.frame("left")[0], "pawLeft")
        self.assertTrue(self.frame("drag")[1])
        self.assertTrue(self.frame("drop")[1])
        self.now += 901
        self.assertFalse(self.frame()[1])
        self.frame(coat="orange")  # Initialize the new controller clock before scrolling.
        self.assertEqual(self.frame("scroll", "orange")[0], "roll")

    def test_clips(self):
        result = self.vm.evaluate("""
            CatClips.names.every(name => {
                for (let i=0; i<=60; ++i) {
                    const s = CatRig.solve(CatClips.clips[name].pose(i/60,0));
                    if (s.tail.length !== 13) return false;
                    const points = [s.head,s.chest,s.pelvis,...s.tail];
                    for (const key of ['legFL','legFR','legBL','legBR']) {
                        const leg=s[key];
                        points.push(leg.hip,leg.knee,leg.paw,leg.toe);
                    }
                    if (!points.every(v=>[v.x,v.y,v.z].every(Number.isFinite))) return false;
                }
                return true;
            })
        """)
        self.assertTrue(result.to_boolean())


if __name__ == "__main__":
    unittest.main()
