ies = []
ies.append({ "iei" : "", "value" : "Control plane service type", "type" : "EPS control plane service type", "reference" : "9.9.3.47", "presence" : "M", "format" : "V", "length" : "1/2"})
ies.append({ "iei" : "78", "value" : "ESM message container", "type" : "ESM message container", "reference" : "9.9.3.15", "presence" : "O", "format" : "TLV-E", "length" : "3-n"})
ies.append({ "iei" : "67", "value" : "NAS message container", "type" : "EPS message container", "reference" : "9.9.3.22", "presence" : "O", "format" : "TLV", "length" : "4-253"})
ies.append({ "iei" : "57", "value" : "EPS bearer context status", "type" : "EPS bearer context status", "reference" : "9.9.2.1", "presence" : "O", "format" : "TLV", "length" : "4"})
ies.append({ "iei" : "D-", "value" : "Device properties", "type" : "Device properties", "reference" : "9.9.2.0A", "presence" : "O", "format" : "TV", "length" : "1"})
ies.append({ "iei" : "29", "value" : "UE request type", "type" : "UE request type", "reference" : "9.9.3.65", "presence" : "O", "format" : "TLV", "length" : "3"})
ies.append({ "iei" : "28", "value" : "Paging restriction", "type" : "Paging restriction", "reference" : "9.9.3.66", "presence" : "O", "format" : "TLV", "length" : "3-5"})
msg_list[key]["ies"] = ies
