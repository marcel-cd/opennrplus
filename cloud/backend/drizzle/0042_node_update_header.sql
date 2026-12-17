-- A node's update report says whether the file's header is read (flags
-- bit 1, doc/stack/update.org "The node's report"): only then does
-- for_this_node say whose the file is. A router of another product on the
-- same hardware model reports false there and holds no update up (rule
-- O1). False for a node whose firmware does not say it.
ALTER TABLE "node_updates" ADD COLUMN "header_read" boolean DEFAULT false NOT NULL;
