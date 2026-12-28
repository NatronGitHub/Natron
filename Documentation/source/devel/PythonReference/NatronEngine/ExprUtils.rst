.. currentmodule:: NatronEngine
.. _ExprUtils:

ExprUtils
*************

Synopsis
--------

Various functions useful for expressions. Most noise functions have been taken from the
Walt Disney Animation Studio SeExpr library. See :ref:`paramExpr-noise` for an example.

The point *p* (and the *period* of :meth:`pnoise<NatronEngine.ExprUtils.pnoise>`) may be a
:class:`Double2DTuple<NatronEngine.Double2DTuple>`, a :class:`Double3DTuple<NatronEngine.Double3DTuple>`,
a :class:`ColorTuple<NatronEngine.ColorTuple>`, or any sequence of numbers (a tuple, a list...) with the
number of items the function needs. Another number of items, or an item that is not a number,
raises :class:`TypeError`.

.. versionchanged:: 2.6
   Any sequence of numbers (a list, a :class:`Double3DTuple<NatronEngine.Double3DTuple>`...), and the
   :class:`TypeError` for an item that is not a number. Up to Natron 2.5, only a Python tuple was
   accepted (a tuple with the wrong number of items raised :class:`TypeError`), and another sequence
   was not checked.

Functions
^^^^^^^^^

- def :meth:`boxstep<NatronEngine.ExprUtils.boxstep>` (x,a)
- def :meth:`linearstep<NatronEngine.ExprUtils.linearstep>` (x,a,b)
- def :meth:`smoothstep<NatronEngine.ExprUtils.smoothstep>` (x,a,b)
- def :meth:`gaussstep<NatronEngine.ExprUtils.gaussstep>` (x,a,b)
- def :meth:`remap<NatronEngine.ExprUtils.remap>` (x,source,range,falloff,interp)
- def :meth:`mix<NatronEngine.ExprUtils.mix>` (x,y,alpha)
- def :meth:`hash<NatronEngine.ExprUtils.hash>` (args)
- def :meth:`noise<NatronEngine.ExprUtils.noise>` (x)
- def :meth:`noise<NatronEngine.ExprUtils.noise>` (p)
- def :meth:`noise<NatronEngine.ExprUtils.noise>` (p)
- def :meth:`noise<NatronEngine.ExprUtils.noise>` (p)
- def :meth:`snoise<NatronEngine.ExprUtils.snoise>` (p)
- def :meth:`vnoise<NatronEngine.ExprUtils.vnoise>` (p)
- def :meth:`cnoise<NatronEngine.ExprUtils.cnoise>` (p)
- def :meth:`snoise4<NatronEngine.ExprUtils.snoise4>` (p)
- def :meth:`vnoise4<NatronEngine.ExprUtils.vnoise4>` (p)
- def :meth:`cnoise4<NatronEngine.ExprUtils.cnoise4>` (p)
- def :meth:`turbulence<NatronEngine.ExprUtils.turbulence>` (p[,ocaves=6, lacunarity=2, gain=0.5])
- def :meth:`vturbulence<NatronEngine.ExprUtils.vturbulence>` (p[,ocaves=6, lacunarity=2, gain=0.5])
- def :meth:`cturbulence<NatronEngine.ExprUtils.cturbulence>` (p[,ocaves=6, lacunarity=2, gain=0.5])
- def :meth:`fbm<NatronEngine.ExprUtils.fbm>` (p[,ocaves=6, lacunarity=2, gain=0.5])
- def :meth:`vfbm<NatronEngine.ExprUtils.vfbm>` (p[,ocaves=6, lacunarity=2, gain=0.5])
- def :meth:`fbm4<NatronEngine.ExprUtils.fbm4>` (p[,ocaves=6, lacunarity=2, gain=0.5])
- def :meth:`vfbm4<NatronEngine.ExprUtils.vfbm4>` (p[,ocaves=6, lacunarity=2, gain=0.5])
- def :meth:`cfbm<NatronEngine.ExprUtils.cfbm>` (p[,ocaves=6, lacunarity=2, gain=0.5])
- def :meth:`cfbm4<NatronEngine.ExprUtils.cfbm4>` (p[,ocaves=6, lacunarity=2, gain=0.5])
- def :meth:`cellnoise<NatronEngine.ExprUtils.cellnoise>` (p)
- def :meth:`ccellnoise<NatronEngine.ExprUtils.ccellnoise>` (p)
- def :meth:`pnoise<NatronEngine.ExprUtils.pnoise>` (p, period)

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: ExprUtils.boxstep(x,a)

    :param x: :class:`float`
    :param a: :class:`float`
    :rtype: :class:`float`

     if x < a then 0 otherwise 1

.. method:: ExprUtils.linearstep(x,a,b)

    :param x: :class:`float`
    :param a: :class:`float`
    :param b: :class:`float`
    :rtype: :class:`float`

     Transitions linearly when a < x < b

.. method:: ExprUtils.smoothstep(x,a,b)

    :param x: :class:`float`
    :param a: :class:`float`
    :param b: :class:`float`
    :rtype: :class:`float`


    Transitions smoothly (cubic) when a < x < b


.. method:: ExprUtils.gaussstep(x,a,b)

    :param x: :class:`float`
    :param a: :class:`float`
    :param b: :class:`float`
    :rtype: :class:`float`

    Transitions smoothly (exponentially) when a < x < b

.. method:: ExprUtils.remap(x,source,range,falloff,interp)

    :param x: :class:`float`
    :param source: :class:`float`
    :param range: :class:`float`
    :param falloff: :class:`float`
    :param interp: :class:`float`
    :rtype: :class:`float`

    General remapping function.
    When **x** is within +/- **range** of **source**, the result is 1.
    The result falls to 0 beyond that range over **falloff** distance.
    The falloff shape is controlled by **interp**:
    linear = 0
    smooth = 1
    gaussian = 2

.. method:: ExprUtils.mix(x,y,alpha)

    :param x: :class:`float`
    :param y: :class:`float`
    :param alpha: :class:`float`
    :rtype: :class:`float`

    Linear interpolation of a and b according to alpha

.. method:: ExprUtils.hash(args)

    :param args: :class:`Sequence`
    :rtype: :class:`float`

    Like random, but with no internal seeds. Any number of seeds may be given
    and the result will be a random function based on all the seeds.

.. method:: ExprUtils.noise(x)

    :param x: :class:`float`
    :rtype: :class:`float`

    Signed 1D noise, between about -0.5 and 0.5: original perlin noise at location (C2 interpolant)

    Every overload of ``noise`` returns a signed value, and 0 when all the coordinates are integers. This is
    not the ``noise`` function of SeExpr, which maps the value to the range from 0 to 1: for that, use
    ``0.5 * ExprUtils.noise(p) + 0.5``.

.. method:: ExprUtils.noise(p)
    :noindex:

    :param p: :class:`Double2DTuple<NatronEngine.Double2DTuple>`
    :rtype: :class:`float`

    Signed 2D noise, mostly between -0.5 and 0.5 and at most about -0.7 to 0.7: original perlin noise at
    location (C2 interpolant)

.. method:: ExprUtils.noise(p)
    :noindex:

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :rtype: :class:`float`

    Signed 3D noise, mostly between -0.5 and 0.5 and at most about -0.7 to 0.7: original perlin noise at
    location (C2 interpolant). This is the same function as :meth:`snoise<NatronEngine.ExprUtils.snoise>`.


.. method:: ExprUtils.noise(p)
    :noindex:

    :param p: :class:`ColorTuple<NatronEngine.ColorTuple>`
    :rtype: :class:`float`

    Signed 4D noise, mostly between -0.5 and 0.5 and at most about -0.7 to 0.7: original perlin noise at
    location (C2 interpolant). This is the same function as :meth:`snoise4<NatronEngine.ExprUtils.snoise4>`.


.. method:: ExprUtils.snoise(p)

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :rtype: :class:`float`


    Signed noise, mostly between -0.5 and 0.5 and at most about -0.7 to 0.7, formed with original perlin noise at location (C2 interpolant)

    .. versionchanged:: 2.6
        A static function, called on the class (``ExprUtils.snoise(p)``) as the other functions are.


.. method:: ExprUtils.vnoise(p)

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :rtype: :class:`Double3DTuple<NatronEngine.Double3DTuple>`

    Vector noise formed with original perlin noise at location (C2 interpolant)

.. method:: ExprUtils.cnoise(p)

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :rtype: :class:`Double3DTuple<NatronEngine.Double3DTuple>`

    Color noise formed with original perlin noise at location (C2 interpolant)

.. method:: ExprUtils.snoise4(p)

    :param p: :class:`ColorTuple<NatronEngine.ColorTuple>`
    :rtype: :class:`float`

    4D signed noise, mostly between -0.5 and 0.5 and at most about -0.7 to 0.7, formed with original perlin noise at location (C2 interpolant)

.. method:: ExprUtils.vnoise4(p)

    :param p: :class:`ColorTuple<NatronEngine.ColorTuple>`
    :rtype: :class:`Double3DTuple<NatronEngine.Double3DTuple>`

    4D vector noise formed with original perlin noise at location (C2 interpolant)

.. method:: ExprUtils.cnoise4(p)

    :param p: :class:`ColorTuple<NatronEngine.ColorTuple>`
    :rtype: :class:`Double3DTuple<NatronEngine.Double3DTuple>`

    4D color noise formed with original perlin noise at location (C2 interpolant)"


.. method:: ExprUtils.turbulence(p[,ocaves=6, lacunarity=2, gain=0.5])

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :param octaves: :class:`int`
    :param lacunarity: :class:`float`
    :param gain: :class:`float`
    :rtype: :class:`float`

     FBM (Fractal Brownian Motion) is a multi-frequency noise function.
     The base frequency is the same as the noise function. The total
     number of frequencies is controlled by **octaves**. The **lacunarity** is the
     spacing between the frequencies - A value of 2 means each octave is
     twice the previous frequency. The **gain** controls how much each
     frequency is scaled relative to the previous frequency.

.. method:: ExprUtils.vturbulence(p[,ocaves=6, lacunarity=2, gain=0.5])

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :param octaves: :class:`int`
    :param lacunarity: :class:`float`
    :param gain: :class:`float`
    :rtype: :class:`Double3DTuple<NatronEngine.Double3DTuple>`

     FBM (Fractal Brownian Motion) is a multi-frequency noise function.
     The base frequency is the same as the noise function. The total
     number of frequencies is controlled by **octaves**. The **lacunarity** is the
     spacing between the frequencies - A value of 2 means each octave is
     twice the previous frequency. The **gain** controls how much each
     frequency is scaled relative to the previous frequency.

.. method:: ExprUtils.cturbulence(p[,ocaves=6, lacunarity=2, gain=0.5])

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :param octaves: :class:`int`
    :param lacunarity: :class:`float`
    :param gain: :class:`float`
    :rtype: :class:`Double3DTuple<NatronEngine.Double3DTuple>`

     FBM (Fractal Brownian Motion) is a multi-frequency noise function.
     The base frequency is the same as the noise function. The total
     number of frequencies is controlled by **octaves**. The **lacunarity** is the
     spacing between the frequencies - A value of 2 means each octave is
     twice the previous frequency. The **gain** controls how much each
     frequency is scaled relative to the previous frequency.

.. method:: ExprUtils.fbm(p[,ocaves=6, lacunarity=2, gain=0.5])

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :param octaves: :class:`int`
    :param lacunarity: :class:`float`
    :param gain: :class:`float`
    :rtype: :class:`float`

     FBM (Fractal Brownian Motion) is a multi-frequency noise function.
     The base frequency is the same as the noise function. The total
     number of frequencies is controlled by **octaves**. The **lacunarity** is the
     spacing between the frequencies - A value of 2 means each octave is
     twice the previous frequency. The **gain** controls how much each
     frequency is scaled relative to the previous frequency.

.. method:: ExprUtils.vfbm(p[,ocaves=6, lacunarity=2, gain=0.5])

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :param octaves: :class:`int`
    :param lacunarity: :class:`float`
    :param gain: :class:`float`
    :rtype: :class:`Double3DTuple<NatronEngine.Double3DTuple>`

     FBM (Fractal Brownian Motion) is a multi-frequency noise function.
     The base frequency is the same as the noise function. The total
     number of frequencies is controlled by **octaves**. The **lacunarity** is the
     spacing between the frequencies - A value of 2 means each octave is
     twice the previous frequency. The **gain** controls how much each
     frequency is scaled relative to the previous frequency.

.. method:: ExprUtils.fbm4(p[,ocaves=6, lacunarity=2, gain=0.5])

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :param octaves: :class:`int`
    :param lacunarity: :class:`float`
    :param gain: :class:`float`
    :rtype: :class:`float`

     FBM (Fractal Brownian Motion) is a multi-frequency noise function.
     The base frequency is the same as the noise function. The total
     number of frequencies is controlled by **octaves**. The **lacunarity** is the
     spacing between the frequencies - A value of 2 means each octave is
     twice the previous frequency. The **gain** controls how much each
     frequency is scaled relative to the previous frequency.

.. method:: ExprUtils.vfbm4(p[,ocaves=6, lacunarity=2, gain=0.5])

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :param octaves: :class:`int`
    :param lacunarity: :class:`float`
    :param gain: :class:`float`
    :rtype: :class:`Double3DTuple<NatronEngine.Double3DTuple>`

     FBM (Fractal Brownian Motion) is a multi-frequency noise function.
     The base frequency is the same as the noise function. The total
     number of frequencies is controlled by **octaves**. The **lacunarity** is the
     spacing between the frequencies - A value of 2 means each octave is
     twice the previous frequency. The **gain** controls how much each
     frequency is scaled relative to the previous frequency.

.. method:: ExprUtils.cfbm(p[,ocaves=6, lacunarity=2, gain=0.5])

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :param octaves: :class:`int`
    :param lacunarity: :class:`float`
    :param gain: :class:`float`
    :rtype: :class:`Double3DTuple<NatronEngine.Double3DTuple>`

     FBM (Fractal Brownian Motion) is a multi-frequency noise function.
     The base frequency is the same as the noise function. The total
     number of frequencies is controlled by **octaves**. The **lacunarity** is the
     spacing between the frequencies - A value of 2 means each octave is
     twice the previous frequency. The **gain** controls how much each
     frequency is scaled relative to the previous frequency.

.. method:: ExprUtils.cfbm4(p[,ocaves=6, lacunarity=2, gain=0.5])

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :param octaves: :class:`int`
    :param lacunarity: :class:`float`
    :param gain: :class:`float`
    :rtype: :class:`Double3DTuple<NatronEngine.Double3DTuple>`

     FBM (Fractal Brownian Motion) is a multi-frequency noise function.
     The base frequency is the same as the noise function. The total
     number of frequencies is controlled by **octaves**. The **lacunarity** is the
     spacing between the frequencies - A value of 2 means each octave is
     twice the previous frequency. The **gain** controls how much each
     frequency is scaled relative to the previous frequency.


.. method:: ExprUtils.cellnoise(p)

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :rtype: :class:`float`

     cellnoise generates a field of constant colored cubes based on the integer location
     This is the same as the prman cellnoise function

.. method:: ExprUtils.ccellnoise(p)

    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :rtype: :class:`Double3DTuple<NatronEngine.Double3DTuple>`

    cellnoise generates a field of constant colored cubes based on the integer location
    This is the same as the prman cellnoise function


.. method:: ExprUtils.pnoise(p, period)


    :param p: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :param period: :class:`Double3DTuple<NatronEngine.Double3DTuple>`
    :rtype: :class:`float`

    Periodic noise


