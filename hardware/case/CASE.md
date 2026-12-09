# Case Design 

The case started from a reference case from: https://www.printables.com/model/502517-watchy-case-with-low-profile-buttons/collections
Thanks for that reference design!

I took it and edited on top:
  - Removed the screw holes
  - Shifted the display UP in order to have a even space in the border around display
    - This required removing the watchy PCB arches on top/bottom
  - Make a new square hole for the solar panel
  - Removed the buttons, instead add M1 holes for screws
  - Make more space inside the case by reducing the supports and the reducing size
  - Many other small changes

# Versions

I uploaded all the versions I have saved, though I recomend the V14 for production (V4 board)
and the V15 for the V5 board.
I have access to all the history in onShape.

- V15: for the V5 board. V14 2 mm shorter at 12 o'clock, with the front deeper for the new solar cell. [OnShape Link](https://cad.onshape.com/documents/3c40abaf85090b07c79fcd27/w/1896b3b0cd361c4ac062c341/e/53d3942db51d4a936ae92a33?renderMode=0&uiState=6a01215aa6802a2ad2a4acb3)
- V16: V15 closed by 4 screws from the back instead of glue.
  In OnShape: [Rear V6](https://cad.onshape.com/documents/3c40abaf85090b07c79fcd27/w/1896b3b0cd361c4ac062c341/e/4d66488c883a43d409aab28e)
  and [Front (V6)](https://cad.onshape.com/documents/3c40abaf85090b07c79fcd27/w/1896b3b0cd361c4ac062c341/e/87ddac369ef3553d2fe9da11),
  the "V16 ..." features at the end of each tree, sized by the variables before them (#scr_x, #hole_d, ...).
  - Screws: M1.2 x 7 thread-forming (PT / ST1.2), pan head up to 2.2 x 0.9 mm.
    An M1.2 x 8 ends 0.1 mm under the front face: cut it to 7, or make the rear 1 mm thicker.
  - Axes at x ±17.15, y 17.55 and -16.55 (STL frame): on the side walls where the corners start,
    0.8 mm outside the board edge, so the board still drops in.
  - Rear: 1.3 mm hole, 2.3 mm counterbore 0.9 mm deep (it opens a small notch in the back chamfer).
  - Front: 1.0 mm pilot hole, blind 0.7 mm under the face, in a boss that ends 0.1 mm above the board.
  - The board rests on 4 bosses at the screws (the old bumps' height) and the front bosses hold it there.
  - Rear bosses 2.7 mm, front bosses 2.4 mm (0.7 mm walls round the holes).
  - The old bumps are 0.3 mm lower; the two at 12 o'clock (under L1, C22 and U7 on V5) are 1.25 mm lower,
    in a pocket that follows the rim 0.3 mm inside it (#low_band) and ends in a 45° chamfer toward the
    strap channel (top edge at |x| 11.2, #low_x), leaving 0.57 mm of wall to the channel.
- V16.1: V16 with thicker screw bosses, after JLC's thin-wall check. The OnShape studios above hold V16.1;
  V16 is the same tree with #rboss_d 2.7, #fboss_d 2.4 and #notch_d 2.5.
  - Rear bosses 3.0 mm (0.85 mm wall), 2.7 mm at the antenna corner (+x, 6 o'clock: the helix ends 1.8 mm
    from the axis, #rboss_d_ant). Front bosses 2.9 mm (0.95 mm wall); at 6 o'clock they stop at the display
    pocket (0.55 mm). The rear tongue notch is 3.0 mm to match.
  - Still under 0.8 mm (JLC's SLA minimum): the strap roofs (0.63-0.70), the rim and lip around the solar cell (0.6),
    the skin between the screw holes and the outside (0.4-0.7), and the counterbore notch edge.

# Important things

The case needs to be UV resistent. If the material is not, then will quickly turn YELLOW.
I used SLA resin and Nylon, and those did not degrade, but other materials probably will.

(ADD picture here of how much it degrades to yellow)

## What is it?

It just tries to keep all the watch inside. Thats it. It doesn´t try to
be amazing or fancy. take it as reference, if you want you can build another one or edit in place small things.

# How to print

I used JLCPCB service to print, since I do not have a good enough 3D printed.
The order was: 
- SLA(Resin) 
- Imagine Black 
- Sanding general

Also I did try this other one for White colour:
- SLS(Nylon) 
- 1172Pro Nylon 
- White 
- No surface finish