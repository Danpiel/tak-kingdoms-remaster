"""Where the files unpacked from the game are: <TAKR_WORK>/x/<archive>/..."""
import os, glob
W = os.environ['TAKR_WORK'].replace('\\', '/').rstrip('/'); X = W + '/x'; G = glob.escape(X)
